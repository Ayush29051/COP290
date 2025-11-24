#include <opencv2/opencv.hpp>
#include <opencv2/video.hpp>
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <iomanip>

using namespace cv;
using namespace std;

class TrafficDensityEstimator {
private:
    Mat homography;
    Mat backgroundFrame;
    vector<Point2f> srcPoints;
    Mat currentImage;
    string windowName;
    double fps;
    
public:
    TrafficDensityEstimator() : fps(15.0) {
        windowName = "Select 4 corners of the road (top-left, top-right, bottom-right, bottom-left)";   
    }
    
    // Mouse callback function (must be static for OpenCV)
    static void mouseCallbackWrapper(int event, int x, int y, int flags, void* userdata) {
        TrafficDensityEstimator* estimator = static_cast<TrafficDensityEstimator*>(userdata);
        estimator->mouseCallback(event, x, y, flags);
    }
    
    void mouseCallback(int event, int x, int y, int flags) {
        if (event == EVENT_LBUTTONDOWN) {
            if (srcPoints.size() < 4) {
                srcPoints.push_back(Point2f(x, y));
                cout << "Point " << srcPoints.size() << ": (" << x << ", " << y << ")" << endl;
                
                // Draw the point on the image
                circle(currentImage, Point(x, y), 5, Scalar(0, 255, 0), -1);
                putText(currentImage, to_string(srcPoints.size()), 
                       Point(x + 10, y + 10), FONT_HERSHEY_SIMPLEX, 
                       0.5, Scalar(0, 255, 0), 2);
                
                // Draw lines between consecutive points
                if (srcPoints.size() > 1) {
                    line(currentImage, srcPoints[srcPoints.size() - 2], 
                         srcPoints[srcPoints.size() - 1], Scalar(0, 255, 0), 2);
                }
                
                // Close the quadrilateral when 4 points are selected
                if (srcPoints.size() == 4) {
                    line(currentImage, srcPoints[3], srcPoints[0], Scalar(0, 255, 0), 2);
                    cout << "\n4 points selected! Press any key to continue..." << endl;
                }
                
                imshow(windowName, currentImage);
            }
        }
    }
    
    // Select 4 points on the background image
    bool selectPoints(const Mat& image) {
        srcPoints.clear();
        currentImage = image.clone();
        
        namedWindow(windowName);
        setMouseCallback(windowName, mouseCallbackWrapper, this);
        
        cout << "\n=== POINT SELECTION ===" << endl;
        cout << "Click on 4 corners of the road stretch in this order:" << endl;
        cout << "1. Top-left corner" << endl;
        cout << "2. Top-right corner" << endl;
        cout << "3. Bottom-right corner" << endl;
        cout << "4. Bottom-left corner" << endl;
        cout << "\nMake sure to select the straight road going towards north" << endl;
        
        imshow(windowName, currentImage);
        waitKey(0);
        destroyWindow(windowName);
        
        if (srcPoints.size() != 4) {
            cerr << "Error: Need exactly 4 points!" << endl;
            return false;
        }
        
        cout << "\nSelected source points:" << endl;
        for (size_t i = 0; i < srcPoints.size(); i++) {
            cout << "  Point " << (i+1) << ": (" << srcPoints[i].x << ", " 
                 << srcPoints[i].y << ")" << endl;
        }
        
        return true;
    }
    
    // Compute homography from selected points
    bool computeHomography(const vector<Point2f>& dstPoints) {
        if (srcPoints.size() != 4) {
            cerr << "Error: Source points not selected!" << endl;
            return false;
        }
        
        homography = findHomography(srcPoints, dstPoints);
        
        cout << "\n=== HOMOGRAPHY MATRIX ===" << endl;
        cout << homography << endl;
        
        return true;
    }
    
    // Apply perspective correction and crop
    Mat correctAndCrop(const Mat& frame, const vector<Point2f>& dstPoints) {
        Mat warped;
        warpPerspective(frame, warped, homography, frame.size());
        
        // Auto-trim black borders
        Mat gray;
        cvtColor(warped, gray, COLOR_BGR2GRAY);
        Mat mask;
        threshold(gray, mask, 1, 255, THRESH_BINARY);
        
        vector<vector<Point>> contours;
        findContours(mask, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);
        
        if (!contours.empty()) {
            Rect bbox = boundingRect(contours[0]);
            for (size_t i = 1; i < contours.size(); i++)
                bbox = bbox | boundingRect(contours[i]);
            
            bbox.x = max(bbox.x, 0);
            bbox.y = max(bbox.y, 0);
            bbox.width = min(bbox.width, warped.cols - bbox.x);
            bbox.height = min(bbox.height, warped.rows - bbox.y);
            
            warped = warped(bbox).clone();
        }
        
        // Crop to destination points
        float minX = dstPoints[0].x, maxX = dstPoints[0].x;
        float minY = dstPoints[0].y, maxY = dstPoints[0].y;
        
        for (const auto& pt : dstPoints) {
            minX = min(minX, pt.x);
            maxX = max(maxX, pt.x);
            minY = min(minY, pt.y);
            maxY = max(maxY, pt.y);
        }
        
        int cropX = static_cast<int>(minX);
        int cropY = static_cast<int>(minY);
        int cropWidth = static_cast<int>(maxX - minX);
        int cropHeight = static_cast<int>(maxY - minY);
        
        if (cropX >= 0 && cropY >= 0 && 
            cropX + cropWidth <= warped.cols && 
            cropY + cropHeight <= warped.rows) {
            return warped(Rect(cropX, cropY, cropWidth, cropHeight)).clone();
        }
        
        return warped;
    }
    
    // Load and prepare background frame
    bool prepareBackground(const string& bgImagePath, const vector<Point2f>& dstPoints) {
        Mat bgImage = imread(bgImagePath);
        if (bgImage.empty()) {
            cerr << "Error: Could not load background image from " << bgImagePath << endl;
            return false;
        }
        
        cout << "\n=== BACKGROUND IMAGE ===" << endl;
        cout << "Loaded: " << bgImagePath << endl;
        cout << "Size: " << bgImage.cols << "x" << bgImage.rows << endl;
        
        // Let user select points on background image
        if (!selectPoints(bgImage)) {
            return false;
        }
        
        // Compute homography
        if (!computeHomography(dstPoints)) {
            return false;
        }
        
        // Process background frame
        backgroundFrame = correctAndCrop(bgImage, dstPoints);
        cvtColor(backgroundFrame, backgroundFrame, COLOR_BGR2GRAY);
        
        cout << "\nBackground processed successfully" << endl;
        cout << "Processed size: " << backgroundFrame.cols << "x" << backgroundFrame.rows << endl;
        
        return true;
    }
    
    // Calculate queue density using background subtraction
    double calculateQueueDensity(const Mat& frame) {
        if (backgroundFrame.empty()) {
            cerr << "Warning: Background frame not loaded" << endl;
            return 0.0;
        }
        
        Mat frameGray;
        cvtColor(frame, frameGray, COLOR_BGR2GRAY);
        
        // Compute absolute difference with background
        Mat diff;
        absdiff(frameGray, backgroundFrame, diff);
        
        // Threshold to get binary mask
        Mat mask;
        threshold(diff, mask, 25, 255, THRESH_BINARY);
        
        // Morphological operations to remove noise and to fill holes
        Mat kernel = getStructuringElement(MORPH_RECT, Size(5, 5));
        morphologyEx(mask, mask, MORPH_CLOSE, kernel);
        morphologyEx(mask, mask, MORPH_OPEN, kernel);
        
        // Count foreground pixels
        int foregroundPixels = countNonZero(mask);
        int totalPixels = mask.rows * mask.cols;
        
        return (double)foregroundPixels / totalPixels;
    }
    
    // Calculate dynamic density using optical flow
    double calculateDynamicDensity(const Mat& prevFrame, const Mat& currFrame) {
        Mat prevGray, currGray;
        cvtColor(prevFrame, prevGray, COLOR_BGR2GRAY);
        cvtColor(currFrame, currGray, COLOR_BGR2GRAY);
        
        // Calculate dense optical flow
        Mat flow;
        calcOpticalFlowFarneback(prevGray, currGray, flow, 
                                0.5,    // pyr_scale
                                3,      // levels
                                15,     // winsize
                                3,      // iterations
                                5,      // poly_n
                                1.2,    // poly_sigma
                                0);     // flags
        
        // Calculate magnitude of motion
        Mat flowParts[2];
        split(flow, flowParts);
        Mat magnitude, angle;
        cartToPolar(flowParts[0], flowParts[1], magnitude, angle, true);
        
        // Threshold to detect significant motion
        Mat motionMask;
        threshold(magnitude, motionMask, 1.0, 255, THRESH_BINARY);
        motionMask.convertTo(motionMask, CV_8U);
        
        // Count moving pixels
        int movingPixels = countNonZero(motionMask);
        int totalPixels = motionMask.rows * motionMask.cols;
        
        return (double)movingPixels / totalPixels;
    }
    
    // Process video and estimate densities
    bool processVideo(const string& videoPath, const vector<Point2f>& dstPoints,
                     int frameSkip = 1, const string& outputFile = "out.txt") {
        VideoCapture cap(videoPath);
        if (!cap.isOpened()) {
            cerr << "Error: Could not open video file: " << videoPath << endl;
            return false;
        }
        
        fps = cap.get(CAP_PROP_FPS);
        int totalFrames = static_cast<int>(cap.get(CAP_PROP_FRAME_COUNT));
        
        cout << "\n=== VIDEO INFORMATION ===" << endl;
        cout << "FPS: " << fps << endl;
        cout << "Total Frames: " << totalFrames << endl;
        cout << "Duration: " << (totalFrames / fps) << " seconds" << endl;
        cout << "Frame Skip: " << frameSkip << " (processing at " << (fps/frameSkip) << " FPS)" << endl;
        
        ofstream outFile(outputFile);
        if (!outFile.is_open()) {
            cerr << "Error: Could not create output file: " << outputFile << endl;
            return false;
        }
        
        // Write header
        outFile << "Time(s)\tQueueDensity\tDynamicDensity" << endl;
        
        cout << "\n=== PROCESSING VIDEO ===" << endl;
        cout << "Time(s)\tQueueDensity\tDynamicDensity" << endl;
        cout << "================================================" << endl;
        
        Mat prevFrame, currFrame;
        int frameCount = 0;
        int processedCount = 0;
        
        while (true) {
            Mat frame;
            cap >> frame;
            
            if (frame.empty())
                break;
            
            frameCount++;
            
            // Skip frames if needed
            if (frameCount % frameSkip != 0)
                continue;
            
            // Apply perspective correction
            currFrame = correctAndCrop(frame, dstPoints);
            
            if (currFrame.empty())
                continue;
            
            double timeInSeconds = frameCount / fps;
            double queueDensity = 0.0;
            double dynamicDensity = 0.0;
            
            // Calculate queue density
            queueDensity = calculateQueueDensity(currFrame);
            
            // Calculate dynamic density (need previous frame)
            if (!prevFrame.empty()) {
                dynamicDensity = calculateDynamicDensity(prevFrame, currFrame);
            }
            
            // Output results
            outFile << fixed << setprecision(2) << timeInSeconds << "\t"
                   << setprecision(4) << queueDensity << "\t"
                   << dynamicDensity << endl;
            
            cout << fixed << setprecision(2) << timeInSeconds << "\t"
                 << setprecision(4) << queueDensity << "\t"
                 << dynamicDensity << endl;
            
            prevFrame = currFrame.clone();
            processedCount++;
        }
        
        outFile.close();
        cap.release();
        
        cout << "\n================================================" << endl;
        cout << "Processing complete!" << endl;
        cout << "Total frames processed: " << processedCount << endl;
        cout << "Output saved to: " << outputFile << endl;
        
        return true;
    }
};

void printUsage(const char* programName) {
    cout << "\n=== USAGE ===" << endl;
    cout << programName << " [frame_skip]" << endl;
    cout << "\nArguments:" << endl;
    cout << "  frame_skip : Process every Nth frame (default: 3, optional)" << endl;
    cout << "\nExample:" << endl;
    cout << "  " << programName << " 3     # Process every 3rd frame (~5 FPS)" << endl;
    cout << "  " << programName << " 5     # Process every 5th frame (~3 FPS)" << endl;
    cout << "  " << programName << "       # Use default (3)" << endl;
    cout << "\nFixed Files:" << endl;
    cout << "  Video:      traffic_video.mp4 (must be in current directory)" << endl;
    cout << "  Background: empty.jpg (must be in current directory)" << endl;
    cout << "\nInteractive:" << endl;
    cout << "  - You will be asked to select 4 corners on empty.jpg" << endl;
    cout << "  - Same points will be used for all video frames" << endl;
    cout << "\nOutput:" << endl;
    cout << "  Creates out.txt with three columns: Time(s), QueueDensity, DynamicDensity" << endl;
}

int main(int argc, char** argv) {
    cout << "======================================================================" << endl;
    cout << "        TRAFFIC DENSITY ESTIMATION - SUBTASK 2" << endl;
    cout << "======================================================================" << endl;
    
    // Fixed file names
    string videoPath = "traffic_video.mp4";
    string backgroundImage = "empty.jpg";
    
    // Get frame skip from command line (optional)
    int frameSkip = 3;  // Default value
    if (argc >= 2) {
        frameSkip = atoi(argv[1]);
    }
    
    // Validate frame skip
    if (frameSkip < 1) {
        cerr << "Error: frame_skip must be >= 1" << endl;
        printUsage(argv[0]);
        return -1;
    }
    
    cout << "\nFixed Input Files:" << endl;
    cout << "  Video: " << videoPath << endl;
    cout << "  Background: " << backgroundImage << endl;
    cout << "  Frame Skip: " << frameSkip << " (processing at ~" << (15/frameSkip) << " FPS)" << endl;
    
    // Destination points (same as Subtask1)
    vector<Point2f> dstPoints = {
        Point2f(472, 52),   // top-left
        Point2f(800, 52),   // top-right
        Point2f(800, 830),  // bottom-right
        Point2f(472, 830)   // bottom-left
    };
    
    cout << "\nDestination points (target rectangle):" << endl;
    cout << "  Top-left:     (472, 52)" << endl;
    cout << "  Top-right:    (800, 52)" << endl;
    cout << "  Bottom-right: (800, 830)" << endl;
    cout << "  Bottom-left:  (472, 830)" << endl;
    
    // Create estimator
    TrafficDensityEstimator estimator;
    
    // Prepare background (includes point selection)
    cout << "\n======================================================================" << endl;
    cout << "STEP 1: SELECT ROAD REGION ON BACKGROUND IMAGE" << endl;
    cout << "======================================================================" << endl;
    
    if (!estimator.prepareBackground(backgroundImage, dstPoints)) {
        cerr << "\nFailed to prepare background image" << endl;
        cerr << "Make sure empty.jpg exists in the current directory!" << endl;
        return -1;
    }
    
    // Process video
    cout << "\n======================================================================" << endl;
    cout << "STEP 2: PROCESS VIDEO" << endl;
    cout << "======================================================================" << endl;
    
    if (!estimator.processVideo(videoPath, dstPoints, frameSkip)) {
        cerr << "\nFailed to process video" << endl;
        cerr << "Make sure traffic_video.mp4 exists in the current directory!" << endl;
        return -1;
    }
    
    cout << "\n======================================================================" << endl;
    cout << "                    PROCESSING COMPLETE!" << endl;
    cout << "======================================================================" << endl;
    cout << "\nNext steps:" << endl;
    cout << "  1. Check out.txt for the raw data" << endl;
    cout << "  2. Plot using: python3 plot_results.py out.txt" << endl;
    cout << "  3. Compare patterns with expected behavior:" << endl;
    cout << "     - After GREEN signal: Dynamic↑, Queue↓" << endl;
    cout << "     - After RED signal:   Dynamic↓, Queue↑" << endl;
    
    return 0;
}