#include <opencv2/opencv.hpp>
#include <opencv2/aruco.hpp>
#include <iostream>
#include <vector>
#include <string>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/videodev2.h>

// Telechips Overlay IOCTL
#define OVERLAY_PUSH_VIDEO_BUFFER 90
typedef struct {
    unsigned int sx, sy, width, height, format, transform;
} overlay_config_t;

typedef struct {
    overlay_config_t cfg;
    unsigned int addr, addr1, addr2, afbc_dec_num, afbc_dec_need;
} overlay_video_buffer_t;

#define DISPLAY_FORMAT_RGB888 14 

struct Buffer {
    void* start;
    size_t length;
    unsigned int phyAddr;
};

int main(int argc, char** argv) {
    std::string deviceName = "/dev/video2";
    int flipMode = -2; // -2 means no flip, -1/0/1 are OpenCV flip modes (both/vertical/horizontal)

    if (argc > 1) { deviceName = "/dev/video" + std::string(argv[1]); }
    if (argc > 2) { flipMode = std::stoi(argv[2]); }

    int width = 800, height = 480;
    int fd = open(deviceName.c_str(), O_RDWR);
    if (fd < 0) { perror("Camera open failed"); return -1; }
    int disp_fd = open("/dev/overlay", O_RDWR);

    struct v4l2_format fmt = {0};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_RGB32;
    fmt.fmt.pix_mp.width = width;
    fmt.fmt.pix_mp.height = height;
    fmt.fmt.pix_mp.num_planes = 1;
    ioctl(fd, VIDIOC_S_FMT, &fmt);
    
    struct v4l2_requestbuffers req = {0};
    req.count = 4;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    ioctl(fd, VIDIOC_REQBUFS, &req);

    Buffer buffers[4];
    for (int i = 0; i < 4; ++i) {
        struct v4l2_plane planes[1];
        struct v4l2_buffer buf = {0};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.index = i;
        buf.m.planes = planes;
        buf.length = 1;
        ioctl(fd, VIDIOC_QUERYBUF, &buf);
        buffers[i].length = buf.m.planes[0].length;
        buffers[i].start = mmap(NULL, buf.m.planes[0].length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buf.m.planes[0].m.mem_offset);
        buffers[i].phyAddr = buf.m.planes[0].reserved[0];
        ioctl(fd, VIDIOC_QBUF, &buf);
    }

    enum v4l2_buf_type v_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    ioctl(fd, VIDIOC_STREAMON, &v_type);

    // Dictionary: 6x6_250 is standard, adding 4x4_50 as fallback
    cv::Ptr<cv::aruco::Dictionary> dict6x6 = cv::aruco::getPredefinedDictionary(cv::aruco::DICT_6X6_250);
    cv::Ptr<cv::aruco::Dictionary> dict4x4 = cv::aruco::getPredefinedDictionary(cv::aruco::DICT_4X4_50);
    cv::Ptr<cv::aruco::DetectorParameters> parameters = cv::aruco::DetectorParameters::create();
    
    // Help detection with small markers or screen blur
    parameters->minMarkerPerimeterRate = 0.03;
    parameters->maxMarkerPerimeterRate = 4.0;

    std::cout << "--- Aruco Debug Mode ---" << std::endl;
    std::cout << "Searching for 6X6_250 and 4X4_50" << std::endl;
    std::cout << "Flip mode: " << flipMode << " (Use: ./app 2 [1=horiz, 0=vert, -1=both])" << std::endl;

    while (true) {
        struct v4l2_plane planes[1];
        struct v4l2_buffer buf = {0};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.m.planes = planes;
        buf.length = 1;

        if (ioctl(fd, VIDIOC_DQBUF, &buf) < 0) break;

        cv::Mat rgbaFrame(height, width, CV_8UC4, buffers[buf.index].start);
        cv::Mat rgbFrame, grayFrame;

        cv::cvtColor(rgbaFrame, rgbFrame, cv::COLOR_RGBA2RGB);

        // [Mirror Fix] If image is mirrored, flip it
        if (flipMode != -2) {
            cv::flip(rgbFrame, rgbFrame, flipMode);
        }

        cv::cvtColor(rgbFrame, grayFrame, cv::COLOR_RGB2GRAY);

        std::vector<int> ids;
        std::vector<std::vector<cv::Point2f>> corners, rejected;

        // Detection with rejected candidates for debugging
        cv::aruco::detectMarkers(grayFrame, dict6x6, corners, ids, parameters, rejected);
        if (ids.empty()) {
            cv::aruco::detectMarkers(grayFrame, dict4x4, corners, ids, parameters, rejected);
        }

        if (!ids.empty()) {
            std::cout << "DETECTED: ";
            for (int id : ids) std::cout << id << " ";
            std::cout << std::endl;
            cv::aruco::drawDetectedMarkers(rgbFrame, corners, ids);
        } else if (!rejected.empty()) {
            // Draw rejected in RED to see if sensor even sees the square
            // If you see red boxes but no detection, it's either DICITONARY mismatch or MIRRORING.
            cv::aruco::drawDetectedMarkers(rgbFrame, rejected, cv::noArray(), cv::Scalar(0, 0, 255));
        }

        // Display results
        memcpy(buffers[buf.index].start, rgbFrame.data, width * height * 3);

        if (disp_fd >= 0) {
            overlay_video_buffer_t overBuffCfg = {0};
            overBuffCfg.cfg.sx = 0; overBuffCfg.cfg.sy = 0;
            overBuffCfg.cfg.width = width; overBuffCfg.cfg.height = height;
            overBuffCfg.cfg.format = DISPLAY_FORMAT_RGB888;
            overBuffCfg.addr = buffers[buf.index].phyAddr; 
            ioctl(disp_fd, OVERLAY_PUSH_VIDEO_BUFFER, &overBuffCfg);
        }
        ioctl(fd, VIDIOC_QBUF, &buf);
    }
    close(fd); if (disp_fd >= 0) close(disp_fd);
    return 0;
}
