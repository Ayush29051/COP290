#include <opencv2/opencv.hpp>
#include <opencv2/video.hpp>
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <iomanip>
#include <pthread.h>
#include <chrono>
#include <queue>
#include <algorithm>

using namespace cv;
using namespace std;
using namespace std::chrono;

// Structure for spatial thread data (Method 3)
struct SpatialThreadData {
    Mat* frameGray;
    Mat* background;
    int startRow;
    int endRow;
    int foregroundPixels;
    Mat localMask;
};

// Structure for temporal thread data (Method 4)
struct TemporalThreadData {
    int threadId;
    int numThreads;
    const vector<Mat>* frames; // Vector of raw frames (NOT corrected & cropped)
    const Mat* background;
    vector<double>* results; // Queue density results, indexed by frame number (1-based)
    double fps;
    Mat* homography; // For perspective correction
    vector<Point2f>* dstPoints; // Destination points for cropping
};

class TrafficDensityEstimator {
private:
    Mat homography;
    Mat backgroundFrame;
    vector<Point2f> srcPoints;
    Mat currentImage;
    string windowName;
    double fps;
    vector<Mat> allFrames; // Store all frames at the beginning
    
    // Multithreading variables
    pthread_mutex_t queueMutex;
    pthread_mutex_t resultMutex;
    
public:
    TrafficDensityEstimator() : fps(15.0) {
        windowName = "Select 4 corners of the road (top-left, top-right, bottom-right, bottom-left)";
        pthread_mutex_init(&queueMutex, NULL);
        pthread_mutex_init(&resultMutex, NULL);
    }
    
    ~TrafficDensityEstimator() {
        pthread_mutex_destroy(&queueMutex);
        pthread_mutex_destroy(&resultMutex);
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
                
                circle(currentImage, Point(x, y), 5, Scalar(0, 255, 0), -1);
                putText(currentImage, to_string(srcPoints.size()), 
                       Point(x + 10, y + 10), FONT_HERSHEY_SIMPLEX, 
                       0.5, Scalar(0, 255, 0), 2);
                
                if (srcPoints.size() > 1) {
                    line(currentImage, srcPoints[srcPoints.size() - 2], 
                         srcPoints[srcPoints.size() - 1], Scalar(0, 255, 0), 2);
                }
                
                if (srcPoints.size() == 4) {
                    line(currentImage, srcPoints[3], srcPoints[0], Scalar(0, 255, 0), 2);
                    cout << "\n4 points selected! Press any key to continue..." << endl;
                }
                
                imshow(windowName, currentImage);
            }
        }
    }
    
    bool selectPoints(const Mat& image) {
        srcPoints.clear();
        currentImage = image.clone();
        
        namedWindow(windowName);
        setMouseCallback(windowName, mouseCallbackWrapper, this);
        
        cout << "\n--- POINT SELECTION ---" << endl;
        cout << "Click on 4 corners of the road stretch in this order:" << endl;
        cout << "1. Top-left corner" << endl;
        cout << "2. Top-right corner" << endl;
        cout << "3. Bottom-right corner" << endl;
        cout << "4. Bottom-left corner" << endl;
        
        imshow(windowName, currentImage);
        waitKey(0);
        destroyWindow(windowName);
        
        if (srcPoints.size() != 4) {
            cerr << "Error: Need exactly 4 points!" << endl;
            return false;
        }
        
        return true;
    }
    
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
    
    Mat correctAndCrop(const Mat& frame, const vector<Point2f>& dstPoints) {
        Mat warped;
        warpPerspective(frame, warped, homography, frame.size());
        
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
    
    bool prepareBackground(const string& bgImagePath, const vector<Point2f>& dstPoints) {
        Mat bgImage = imread(bgImagePath);
        if (bgImage.empty()) {
            cerr << "Error: Could not load background image from " << bgImagePath << endl;
            return false;
        }
        
        cout << "\n=== BACKGROUND IMAGE ===" << endl;
        cout << "Loaded: " << bgImagePath << endl;
        cout << "Size: " << bgImage.cols << "x" << bgImage.rows << endl;
        
        if (!selectPoints(bgImage)) {
            return false;
        }
        
        if (!computeHomography(dstPoints)) {
            return false;
        }
        
        backgroundFrame = correctAndCrop(bgImage, dstPoints);
        cvtColor(backgroundFrame, backgroundFrame, COLOR_BGR2GRAY);
        
        cout << "\nBackground processed successfully" << endl;
        cout << "Processed size: " << backgroundFrame.cols << "x" << backgroundFrame.rows << endl;
        
        return true;
    }
    
    // Load all frames from video
    bool loadAllFrames(const string& videoPath) {
        VideoCapture cap(videoPath);
        if (!cap.isOpened()) {
            cerr << "Error: Could not open video file: " << videoPath << endl;
            return false;
        }
        
        fps = cap.get(CAP_PROP_FPS);
        int totalFrames = static_cast<int>(cap.get(CAP_PROP_FRAME_COUNT));
        
        cout << "\n=== LOADING ALL FRAMES ===" << endl;
        cout << "FPS: " << fps << endl;
        cout << "Total Frames: " << totalFrames << endl;
        cout << "Duration: " << (totalFrames / fps) << " seconds" << endl;
        
        allFrames.clear();
        allFrames.reserve(totalFrames);
        
        int loadedCount = 0;
        while (true) {
            Mat frame;
            cap >> frame;
            
            if (frame.empty())
                break;
            
            allFrames.push_back(frame.clone());
            loadedCount++;
            
            if (loadedCount % 100 == 0) {
                cout << "Loaded " << loadedCount << " frames..." << endl;
            }
        }
        
        cout << "All " << loadedCount << " frames loaded into memory" << endl;
        cap.release();
        
        return true;
    }
    
    // Original single-threaded queue density calculation
    double calculateQueueDensity(const Mat& frame) {
        if (backgroundFrame.empty()) {
            cerr << "Warning: Background frame not loaded" << endl;
            return 0.0;
        }
        
        Mat frameGray;
        cvtColor(frame, frameGray, COLOR_BGR2GRAY);
        
        Mat diff;
        absdiff(frameGray, backgroundFrame, diff);
        
        Mat mask;
        threshold(diff, mask, 25, 255, THRESH_BINARY);
        
        Mat kernel = getStructuringElement(MORPH_RECT, Size(5, 5));
        // fills holes- dilation -> erosion
        morphologyEx(mask, mask, MORPH_CLOSE, kernel); 
        // removes noises- erosion -> dilation
        morphologyEx(mask, mask, MORPH_OPEN, kernel);
        // after both vehicles become solid blobs and noise is removed
        

        int foregroundPixels = countNonZero(mask);
        int totalPixels = mask.rows * mask.cols;
        
        return (double)foregroundPixels / totalPixels;
    }
    
    // METHOD 3: Spatial threading - static thread function
    static void* spatialThreadFunction(void* arg) {
        SpatialThreadData* data = static_cast<SpatialThreadData*>(arg);
        
        Mat frameRegion = (*data->frameGray)(Range(data->startRow, data->endRow), Range::all());
        Mat bgRegion = (*data->background)(Range(data->startRow, data->endRow), Range::all());
        
        Mat diff, mask;
        absdiff(frameRegion, bgRegion, diff);
        threshold(diff, mask, 25, 255, THRESH_BINARY);
        
        Mat kernel = getStructuringElement(MORPH_RECT, Size(5, 5));
        morphologyEx(mask, mask, MORPH_CLOSE, kernel);
        morphologyEx(mask, mask, MORPH_OPEN, kernel);
        
        data->foregroundPixels = countNonZero(mask);
        data->localMask = mask;
        
        return NULL;
    }
    
    // METHOD 3: Calculate queue density with spatial parallelism
    double calculateQueueDensitySpatial(const Mat& frame, int numThreads) {
        if (backgroundFrame.empty()) {
            cerr << "Warning: Background frame not loaded" << endl;
            return 0.0;
        }
        
        Mat frameGray;
        cvtColor(frame, frameGray, COLOR_BGR2GRAY);
        
        vector<pthread_t> threads(numThreads);
        vector<SpatialThreadData> threadData(numThreads);
        
        int rowsPerThread = frameGray.rows / numThreads;
        
        for (int i = 0; i < numThreads; i++) {
            threadData[i].frameGray = &frameGray;
            threadData[i].background = &backgroundFrame;
            threadData[i].startRow = i * rowsPerThread;
            threadData[i].endRow = (i == numThreads - 1) ? frameGray.rows : (i + 1) * rowsPerThread;
            threadData[i].foregroundPixels = 0;
            
            pthread_create(&threads[i], NULL, spatialThreadFunction, &threadData[i]);
        }
        
        int totalForeground = 0;
        for (int i = 0; i < numThreads; i++) {
            pthread_join(threads[i], NULL);
            totalForeground += threadData[i].foregroundPixels;
        }
        
        int totalPixels = frameGray.rows * frameGray.cols;
        return (double)totalForeground / totalPixels;
    }
    
    // METHOD 4: Temporal threading - static thread function
    static void* temporalThreadFunction(void* arg) {
        TemporalThreadData* data = static_cast<TemporalThreadData*>(arg);

        int totalFrames = data->frames->size();

        for (int i = data->threadId; i < totalFrames; i += data->numThreads) {
            const Mat& rawFrame = (*(data->frames))[i];
            if (rawFrame.empty()) continue;

            // Perform correct and crop inside the thread
            Mat warped;
            warpPerspective(rawFrame, warped, *(data->homography), rawFrame.size());
            
            float minX = (*data->dstPoints)[0].x, maxX = (*data->dstPoints)[0].x;
            float minY = (*data->dstPoints)[0].y, maxY = (*data->dstPoints)[0].y;
            
            for (const auto& pt : *(data->dstPoints)) {
                minX = min(minX, pt.x);
                maxX = max(maxX, pt.x);
                minY = min(minY, pt.y);
                maxY = max(maxY, pt.y);
            }
            
            int cropX = static_cast<int>(minX);
            int cropY = static_cast<int>(minY);
            int cropWidth = static_cast<int>(maxX - minX);
            int cropHeight = static_cast<int>(maxY - minY);
            
            Mat frame;
            if (cropX >= 0 && cropY >= 0 && 
                cropX + cropWidth <= warped.cols && 
                cropY + cropHeight <= warped.rows) {
                frame = warped(Rect(cropX, cropY, cropWidth, cropHeight)).clone();
            } else {
                frame = warped;
            }

            if (frame.empty()) continue;

            Mat frameGray;
            cvtColor(frame, frameGray, COLOR_BGR2GRAY);

            Mat diff;
            absdiff(frameGray, *(data->background), diff);

            Mat mask;
            threshold(diff, mask, 25, 255, THRESH_BINARY);

            Mat kernel = getStructuringElement(MORPH_RECT, Size(5, 5));
            morphologyEx(mask, mask, MORPH_CLOSE, kernel);
            morphologyEx(mask, mask, MORPH_OPEN, kernel);

            int foregroundPixels = countNonZero(mask);
            int totalPixels = mask.rows * mask.cols;
            double density = (double)foregroundPixels / totalPixels;

            // Direct write (possible false sharing but fine)
            (*data->results)[i] = density;
        }

        return NULL;
    }

    
    // Main processing function that handles all methods
    bool processVideo(const string& videoPath, const vector<Point2f>& dstPoints,
                     int method = 0, int parameter = 1, const string& outputFile = "out.txt") {
        
        string methodName;
        switch(method) {
            case 0: methodName = "Baseline (Single Thread)"; break;
            case 1: methodName = "Frame Subsampling"; break;
            case 2: methodName = "Resolution Reduction"; break;
            case 3: methodName = "Spatial Threading"; break;
            case 4: methodName = "Temporal Threading"; break;
            default: methodName = "Unknown"; break;
        }
        
        cout << "\nMethod: " << methodName << endl;
        cout << "Parameter: " << parameter;
        
        switch(method) {
            case 1: cout << " (process every " << parameter << " frame(s))"; break;
            case 2: cout << " (scale factor: 1/" << parameter << ")"; break;
            case 3: 
            case 4: cout << " (" << parameter << " thread(s))"; break;
        }
        cout << endl;
        
        bool success = false;
        switch(method) {
            case 0: // Baseline
                success = processVideoBaseline(dstPoints, outputFile);
                break;
            case 1: // Frame subsampling
                success = processVideoFrameSkip(dstPoints, parameter, outputFile);
                break;
            case 2: // Resolution reduction
                success = processVideoResolution(videoPath, dstPoints, parameter, outputFile);
                break;
            case 3: // Spatial threading
                success = processVideoSpatial(dstPoints, parameter, outputFile);
                break;
            case 4: // Temporal threading
                success = processVideoTemporal(dstPoints, parameter, outputFile);
                break;
            default:
                cerr << "Error: Invalid method number" << endl;
                return false;
        }
        
        return success;
    }
    
private:
    // METHOD 0: Baseline - single threaded, process all frames
    bool processVideoBaseline(const vector<Point2f>& dstPoints,
                             const string& outputFile) {
        ofstream outFile(outputFile);
        if (!outFile.is_open()) {
            cerr << "Error: Could not create output file: " << outputFile << endl;
            return false;
        }
        
        outFile << "Time(s)\tQueueDensity" << endl;
        
        cout << "\n=== PROCESSING VIDEO ===" << endl;
        
        int frameCount = 0;
        auto startTime = high_resolution_clock::now();
        
        for (const Mat& frame : allFrames) {
            if (frame.empty())
                continue;
            
            frameCount++;
            
            Mat currFrame = correctAndCrop(frame, dstPoints);
            if (currFrame.empty())
                continue;
            
            double timeInSeconds = frameCount / fps;
            double queueDensity = calculateQueueDensity(currFrame);
            
            outFile << fixed << setprecision(2) << timeInSeconds << "\t"
                   << setprecision(4) << queueDensity << endl;
            
            if (frameCount % 100 == 0) {
                cout << "Processed frame " << frameCount << endl;
            }
        }
        
        auto endTime = high_resolution_clock::now();
        auto duration = duration_cast<milliseconds>(endTime - startTime);
        
        outFile.close();
        
        cout << "\nProcessing complete!" << endl;
        cout << "Frames processed: " << frameCount << endl;
        cout << "Total runtime: " << (duration.count() / 1000.0) << " seconds" << endl;
        cout << "Output saved to: " << outputFile << endl;
        
        return true;
    }
    
    // METHOD 1: Frame subsampling
    bool processVideoFrameSkip(const vector<Point2f>& dstPoints,
                               int frameSkip, const string& outputFile) {
        ofstream outFile(outputFile);
        if (!outFile.is_open()) {
            cerr << "Error: Could not create output file: " << outputFile << endl;
            return false;
        }
        
        outFile << "Time(s)\tQueueDensity" << endl;
        
        cout << "\n=== PROCESSING VIDEO ===" << endl;
        
        int frameCount = 0;
        int processedCount = 0;
        double lastDensity = 0.0;
        
        auto startTime = high_resolution_clock::now();
        
        for (const Mat& frame : allFrames) {
            if (frame.empty())
                continue;
            
            frameCount++;
            double timeInSeconds = frameCount / fps;
            
            // Process every frameSkip-th frame
            if (frameCount % frameSkip == 1) {
                Mat currFrame = correctAndCrop(frame, dstPoints);
                if (!currFrame.empty()) {
                    lastDensity = calculateQueueDensity(currFrame);
                    processedCount++;
                }
            }
            
            // Write output for all frames (using last computed density for skipped frames)
            outFile << fixed << setprecision(2) << timeInSeconds << "\t"
                   << setprecision(4) << lastDensity << endl;
            
            if (frameCount % 100 == 0) {
                cout << "Processed frame " << frameCount << " (computed: " << processedCount << ")" << endl;
            }
        }
        
        auto endTime = high_resolution_clock::now();
        auto duration = duration_cast<milliseconds>(endTime - startTime);
        
        outFile.close();
        
        cout << "\nProcessing complete!" << endl;
        cout << "Total frames: " << frameCount << endl;
        cout << "Frames actually processed: " << processedCount << endl;
        cout << "Total runtime: " << (duration.count() / 1000.0) << " seconds" << endl;
        cout << "Output saved to: " << outputFile << endl;
        
        return true;
    }
    
    // METHOD 2: Resolution reduction
    bool processVideoResolution(const string& videoPath, const vector<Point2f>& dstPoints,
                               int scaleFactor, const string& outputFile) {
        ofstream outFile(outputFile);
        if (!outFile.is_open()) {
            cerr << "Error: Could not create output file: " << outputFile << endl;
            return false;
        }
        
        outFile << "Time(s)\tQueueDensity" << endl;
        
        cout << "\n=== PROCESSING VIDEO ===" << endl;
        cout << "Resolution scale factor: 1/" << scaleFactor << endl;
        
        // Compute homography with original points (no scaling)
        Mat homography = findHomography(srcPoints, dstPoints);
        
        // Calculate crop region from original destination points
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
        
        // Scale down the background frame once (after determining crop region)
        Mat scaledBackground;
        resize(backgroundFrame, scaledBackground, 
               Size(backgroundFrame.cols / scaleFactor, backgroundFrame.rows / scaleFactor));
        
        int frameCount = 0;
        auto startTime = high_resolution_clock::now();
        
        for (const Mat& frame : allFrames) {
            if (frame.empty())
                continue;
            
            frameCount++;
            
            // Apply warp perspective with original frame and homography
            Mat warped;
            warpPerspective(frame, warped, homography, frame.size());
            
            // Crop the warped frame using original coordinates
            Mat croppedFrame;
            if (cropX >= 0 && cropY >= 0 && 
                cropX + cropWidth <= warped.cols && 
                cropY + cropHeight <= warped.rows) {
                croppedFrame = warped(Rect(cropX, cropY, cropWidth, cropHeight)).clone();
            } else {
                croppedFrame = warped;
            }
            
            if (croppedFrame.empty())
                continue;
            
            // NOW resize the cropped frame
            Mat resizedFrame;
            resize(croppedFrame, resizedFrame, 
                   Size(croppedFrame.cols / scaleFactor, croppedFrame.rows / scaleFactor));
            
            // Process with resized frame
            Mat frameGray;
            cvtColor(resizedFrame, frameGray, COLOR_BGR2GRAY);
            
            Mat diff;
            absdiff(frameGray, scaledBackground, diff);
            
            Mat mask;
            threshold(diff, mask, 25, 255, THRESH_BINARY);
            
            Mat kernel = getStructuringElement(MORPH_RECT, Size(5, 5));
            morphologyEx(mask, mask, MORPH_CLOSE, kernel);
            morphologyEx(mask, mask, MORPH_OPEN, kernel);
            
            int foregroundPixels = countNonZero(mask);
            int totalPixels = mask.rows * mask.cols;
            double queueDensity = (double)foregroundPixels / totalPixels;
            
            double timeInSeconds = frameCount / fps;
            outFile << fixed << setprecision(2) << timeInSeconds << "\t"
                   << setprecision(4) << queueDensity << endl;
            
            if (frameCount % 100 == 0) {
                cout << "Processed frame " << frameCount << endl;
            }
        }
        
        auto endTime = high_resolution_clock::now();
        auto duration = duration_cast<milliseconds>(endTime - startTime);
        
        outFile.close();
        
        cout << "\nProcessing complete!" << endl;
        cout << "Frames processed: " << frameCount << endl;
        cout << "Total runtime: " << (duration.count() / 1000.0) << " seconds" << endl;
        cout << "Output saved to: " << outputFile << endl;
        
        return true;
    }
    
    // METHOD 3: Spatial threading
    bool processVideoSpatial(const vector<Point2f>& dstPoints,
                            int numThreads, const string& outputFile) {
        ofstream outFile(outputFile);
        if (!outFile.is_open()) {
            cerr << "Error: Could not create output file: " << outputFile << endl;
            return false;
        }
        
        outFile << "Time(s)\tQueueDensity" << endl;
        
        cout << "\n=== PROCESSING VIDEO ===" << endl;
        
        int frameCount = 0;
        auto startTime = high_resolution_clock::now();
        
        for (const Mat& frame : allFrames) {
            if (frame.empty())
                continue;
            
            frameCount++;
            
            Mat currFrame = correctAndCrop(frame, dstPoints);
            if (currFrame.empty())
                continue;
            
            double timeInSeconds = frameCount / fps;
            double queueDensity = calculateQueueDensitySpatial(currFrame, numThreads);
            
            outFile << fixed << setprecision(2) << timeInSeconds << "\t"
                   << setprecision(4) << queueDensity << endl;
            
            if (frameCount % 100 == 0) {
                cout << "Processed frame " << frameCount << endl;
            }
        }
        
        auto endTime = high_resolution_clock::now();
        auto duration = duration_cast<milliseconds>(endTime - startTime);
        
        outFile.close();
        
        cout << "\nProcessing complete!" << endl;
        cout << "Frames processed: " << frameCount << endl;
        cout << "Total runtime: " << (duration.count() / 1000.0) << " seconds" << endl;
        cout << "Output saved to: " << outputFile << endl;
        
        return true;
    }
    
    // METHOD 4: Temporal threading
    bool processVideoTemporal(const vector<Point2f>& dstPoints,
                             int numThreads, const string& outputFile) {
        auto startTime = high_resolution_clock::now();

        vector<double> results(allFrames.size(), 0.0);

        vector<pthread_t> threads(numThreads);
        vector<TemporalThreadData> threadData(numThreads);
        

        for (int i = 0; i < numThreads; i++) {
            threadData[i].threadId = i;
            threadData[i].numThreads = numThreads;
            threadData[i].frames = &allFrames;
            threadData[i].background = &backgroundFrame;
            threadData[i].results = &results;
            threadData[i].fps = fps;
            threadData[i].homography = &homography;
            threadData[i].dstPoints = const_cast<vector<Point2f>*>(&dstPoints);

            pthread_create(&threads[i], NULL, temporalThreadFunction, &threadData[i]);
        }

        for (int i = 0; i < numThreads; i++) {
            pthread_join(threads[i], NULL);
        }

        // Output
        ofstream outFile(outputFile);
        if (!outFile.is_open()) return false;

        outFile << "Time(s)\tQueueDensity" << endl;

        for (int i = 0; i < results.size(); i++) {
            double timeInSeconds = (i + 1) / fps;
            outFile << fixed << setprecision(2) << timeInSeconds << "\t"
            << setprecision(4) << results[i] << endl;
        }

        outFile.close();
        auto endTime = high_resolution_clock::now();
        auto duration = duration_cast<milliseconds>(endTime - startTime);
        cout << "Total runtime: " << (duration.count() / 1000.0) << " seconds" << endl;
        
        return true;
    }
};

void printUsage(const char* programName) {
    cout << "\n=== USAGE ===" << endl;
    cout << programName << " [method] [parameter]" << endl;
    cout << "\nMethods:" << endl;
    cout << "  0 : Baseline (single thread, all frames)" << endl;
    cout << "  1 : Frame subsampling (parameter = frame skip)" << endl;
    cout << "  2 : Resolution reduction (parameter = scale factor)" << endl;
    cout << "  3 : Spatial threading (parameter = num threads)" << endl;
    cout << "  4 : Temporal threading (parameter = num threads)" << endl;
    cout << "\nExamples:" << endl;
    cout << "  " << programName << " 0 1          # Baseline" << endl;
    cout << "  " << programName << " 1 5          # Process every 5th frame" << endl;
    cout << "  " << programName << " 2 2          # Half resolution (1/2)" << endl;
    cout << "  " << programName << " 3 4          # Spatial with 4 threads" << endl;
    cout << "  " << programName << " 4 2          # Temporal with 2 threads" << endl;
}

// Helper function to calculate RMS error between two output files
double calculateRMSError(const string& baselineFile, const string& methodFile) {
ifstream baseline(baselineFile);
ifstream method(methodFile);
if (!baseline.is_open() || !method.is_open()) {
    cerr << "Error: Could not open files for RMS calculation" << endl;
    return -1.0;
}

string headerLine;
getline(baseline, headerLine); // Skip header
getline(method, headerLine);   // Skip header

double sumSquaredError = 0.0;
int count = 0;

while (baseline && method) {
    double baseTime, baseDensity;
    double methTime, methDensity;
    
    if (baseline >> baseTime >> baseDensity && method >> methTime >> methDensity) {
        double error = baseDensity - methDensity;
        sumSquaredError += error * error;
        count++;
    }
}

baseline.close();
method.close();

if (count == 0) return -1.0;

return sqrt(sumSquaredError / count);
}
int main(int argc, char** argv) {
cout << "======================================================================" << endl;
cout << "     TRAFFIC DENSITY ESTIMATION - COMPREHENSIVE TRADE-OFF ANALYSIS" << endl;
cout << "======================================================================" << endl;
string videoPath = "traffic_video.mp4";
string backgroundImage = "empty.jpg";

// Define destination points for perspective correction
vector<Point2f> dstPoints = {
    Point2f(472, 52),
    Point2f(800, 52),
    Point2f(800, 830),
    Point2f(472, 830)
};

TrafficDensityEstimator estimator;

// Prepare background once
if (!estimator.prepareBackground(backgroundImage, dstPoints)) {
    cerr << "\nFailed to prepare background image" << endl;
    return -1;
}

// Load all frames once (not counted in runtime)
if (!estimator.loadAllFrames(videoPath)) {
    cerr << "\nFailed to load video frames" << endl;
    return -1;
}

// Create analysis directory structure
// system("mkdir -p ../analysis/baseline");
// system("mkdir -p ../analysis/method_1");
// system("mkdir -p ../analysis/method_2");
// system("mkdir -p ../analysis/method_3");
// system("mkdir -p ../analysis/method_4");

// ============================
// STEP 1: Run Baseline (Method 0)
// ============================
cout << "\n" << string(70, '=') << endl;
cout << "RUNNING BASELINE" << endl;
cout << string(70, '=') << endl;

string baselineOutputFile = "../analysis/baseline/output.txt";

auto baselineStart = high_resolution_clock::now();
if (!estimator.processVideo(videoPath, dstPoints, 0, 1, baselineOutputFile)) {
    cerr << "Failed to process baseline" << endl;
    return -1;
}
auto baselineEnd = high_resolution_clock::now();
double baselineTime = duration_cast<milliseconds>(baselineEnd - baselineStart).count() / 1000.0;

// Write baseline metadata
ofstream baselineMeta("../analysis/baseline/metadata.txt");
baselineMeta << "Time(s)\tUtility" << endl;
baselineMeta << fixed << setprecision(4) << baselineTime << "\t1.0000" << endl;
baselineMeta.close();

cout << "Baseline time: " << baselineTime << " seconds" << endl;

// ============================
// STEP 2: Method 1 - Frame Subsampling
// ============================
vector<int> method1_params = {5, 10, 15, 20, 25, 30, 35, 40};
ofstream method1Meta("../analysis/method_1/metadata.txt");
method1Meta << "Parameter\tTime(s)\tUtility" << endl;

cout << "\n" << string(70, '=') << endl;
cout << "RUNNING METHOD 1: FRAME SUBSAMPLING" << endl;
cout << string(70, '=') << endl;

for (int param : method1_params) {
    cout << "\n--- Processing with parameter: " << param << " ---" << endl;
    
    string outputFile = "../analysis/method_1/output_param_" + to_string(param) + ".txt";
    
    auto start = high_resolution_clock::now();
    if (!estimator.processVideo(videoPath, dstPoints, 1, param, outputFile)) {
        cerr << "Failed to process method 1 with param " << param << endl;
        continue;
    }
    auto end = high_resolution_clock::now();
    double timeTaken = duration_cast<milliseconds>(end - start).count() / 1000.0;
    
    // Calculate RMS error
    double rmsError = calculateRMSError(baselineOutputFile, outputFile);
    double utility = 1.0 / (1.0 + rmsError);
    
    method1Meta << param << "\t" << fixed << setprecision(4) 
               << timeTaken << "\t" << utility << endl;
    
    cout << "Time: " << timeTaken << "s, RMS Error: " << rmsError 
         << ", Utility: " << utility << endl;
}
method1Meta.close();

// ============================
// STEP 3: Method 2 - Resolution Reduction
// ============================
vector<int> method2_params = {2, 3, 4, 5, 6, 7, 8, 9, 10};
ofstream method2Meta("../analysis/method_2/metadata.txt");
method2Meta << "Parameter\tTime(s)\tUtility" << endl;

cout << "\n" << string(70, '=') << endl;
cout << "RUNNING METHOD 2: RESOLUTION REDUCTION" << endl;
cout << string(70, '=') << endl;

for (int param : method2_params) {
    cout << "\n--- Processing with parameter: " << param << " ---" << endl;
    
    string outputFile = "../analysis/method_2/output_param_" + to_string(param) + ".txt";
    
    auto start = high_resolution_clock::now();
    if (!estimator.processVideo(videoPath, dstPoints, 2, param, outputFile)) {
        cerr << "Failed to process method 2 with param " << param << endl;
        continue;
    }
    auto end = high_resolution_clock::now();
    double timeTaken = duration_cast<milliseconds>(end - start).count() / 1000.0;
    
    // Calculate RMS error
    double rmsError = calculateRMSError(baselineOutputFile, outputFile);
    double utility = 1.0 / (1.0 + rmsError);
    
    method2Meta << param << "\t" << fixed << setprecision(4) 
               << timeTaken << "\t" << utility << endl;
    
    cout << "Time: " << timeTaken << "s, RMS Error: " << rmsError 
         << ", Utility: " << utility << endl;
}
method2Meta.close();

// ============================
// STEP 4: Method 3 - Spatial Threading
// ============================
vector<int> method3_params = {2, 4, 6, 8};
ofstream method3Meta("../analysis/method_3/metadata.txt");
method3Meta << "Parameter\tTime(s)\tUtility" << endl;

cout << "\n" << string(70, '=') << endl;
cout << "RUNNING METHOD 3: SPATIAL THREADING" << endl;
cout << string(70, '=') << endl;

for (int param : method3_params) {
    cout << "\n--- Processing with parameter: " << param << " threads ---" << endl;
    
    string outputFile = "../analysis/method_3/output_param_" + to_string(param) + ".txt";
    
    auto start = high_resolution_clock::now();
    if (!estimator.processVideo(videoPath, dstPoints, 3, param, outputFile)) {
        cerr << "Failed to process method 3 with param " << param << endl;
        continue;
    }
    auto end = high_resolution_clock::now();
    double timeTaken = duration_cast<milliseconds>(end - start).count() / 1000.0;
    
    // Calculate RMS error
    double rmsError = calculateRMSError(baselineOutputFile, outputFile);
    double utility = 1.0 / (1.0 + rmsError);
    
    method3Meta << param << "\t" << fixed << setprecision(4) 
               << timeTaken << "\t" << utility << endl;
    
    cout << "Time: " << timeTaken << "s, RMS Error: " << rmsError 
         << ", Utility: " << utility << endl;
}
method3Meta.close();

// ============================
// STEP 5: Method 4 - Temporal Threading
// ============================
vector<int> method4_params = {2, 4, 6, 8};
ofstream method4Meta("../analysis/method_4/metadata.txt");
method4Meta << "Parameter\tTime(s)\tUtility" << endl;

cout << "\n" << string(70, '=') << endl;
cout << "RUNNING METHOD 4: TEMPORAL THREADING" << endl;
cout << string(70, '=') << endl;

for (int param : method4_params) {
    cout << "\n--- Processing with parameter: " << param << " threads ---" << endl;
    
    string outputFile = "../analysis/method_4/output_param_" + to_string(param) + ".txt";
    
    auto start = high_resolution_clock::now();
    if (!estimator.processVideo(videoPath, dstPoints, 4, param, outputFile)) {
        cerr << "Failed to process method 4 with param " << param << endl;
        continue;
    }
    auto end = high_resolution_clock::now();
    double timeTaken = duration_cast<milliseconds>(end - start).count() / 1000.0;
    
    // Calculate RMS error
    double rmsError = calculateRMSError(baselineOutputFile, outputFile);
    double utility = 1.0 / (1.0 + rmsError);
    
    method4Meta << param << "\t" << fixed << setprecision(4) 
               << timeTaken << "\t" << utility << endl;
    
    cout << "Time: " << timeTaken << "s, RMS Error: " << rmsError 
         << ", Utility: " << utility << endl;
}
method4Meta.close();

// ============================
// FINAL SUMMARY
// ============================
cout << "\n" << string(70, '=') << endl;
cout << "ALL PROCESSING COMPLETE!" << endl;
cout << string(70, '=') << endl;
cout << "\nResults saved in ../analysis/ directory" << endl;
cout << "Directory structure:" << endl;
cout << "  baseline/     - baseline output and metadata" << endl;
cout << "  method_1/     - frame subsampling results" << endl;
cout << "  method_2/     - resolution reduction results" << endl;
cout << "  method_3/     - spatial threading results" << endl;
cout << "  method_4/     - temporal threading results" << endl;
cout << "\nEach method directory contains:" << endl;
cout << "  - output_param_X.txt : Raw queue density data" << endl;
cout << "  - metadata.txt       : Time and utility metrics" << endl;
cout << string(70, '=') << endl;

return 0;
}
