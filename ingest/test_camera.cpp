#include <opencv2/opencv.hpp>
#include <iostream>

int main() {
    cv::VideoCapture cap(0); // 0 = default webcam
    if (!cap.isOpened()) {
        std::cerr << "❌ Cannot open webcam!" << std::endl;
        return -1;
    }

    cv::Mat frame;
    while (true) {
        cap >> frame;
        if (frame.empty()) {
            std::cerr << "❌ Blank frame grabbed!" << std::endl;
            break;
        }
        cv::imshow("Webcam Test", frame);

        if (cv::waitKey(30) == 27) { // ESC key
            break;
        }
    }
    return 0;
}
