cmake_minimum_required(VERSION 3.0)
project(ArucoDetector)

find_package(OpenCV REQUIRED)

add_executable(aruco_detector aruco_detector.cpp)
target_link_libraries(aruco_detector ${OpenCV_LIBS})

message(STATUS "OpenCV found: ${OpenCV_VERSION}")
message(STATUS "OpenCV include directories: ${OpenCV_INCLUDE_DIRS}")
message(STATUS "OpenCV libraries: ${OpenCV_LIBS}")
