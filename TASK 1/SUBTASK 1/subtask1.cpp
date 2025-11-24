#include <opencv2/opencv.hpp>
#include <iostream>
#include <vector>

using namespace cv;
using namespace std;

class PerspectiveCorrector {
private:
    vector<Point2f> srcPoints;
    Mat currentImage;
    string windowName;
    
public:
    PerspectiveCorrector() {
        windowName = "Select 4 corners of the road (top-left, top-right, bottom-right, bottom-left)";
    }
    
    // Mouse callback function (must be static for OpenCV)
    static void mouseCallbackWrapper(int event, int x, int y, int flags, void* userdata) {
        PerspectiveCorrector* corrector = static_cast<PerspectiveCorrector*>(userdata);
        corrector->mouseCallback(event, x, y, flags);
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
    
    vector<Point2f> selectPoints(const Mat& image) {
        srcPoints.clear();
        currentImage = image.clone();
        
        namedWindow(windowName);
        setMouseCallback(windowName, mouseCallbackWrapper, this);
        
        cout << "\nClick on 4 corners of the road stretch in this order:" << endl;
        cout << "1. Top-left corner" << endl;
        cout << "2. Top-right corner" << endl;
        cout << "3. Bottom-right corner" << endl;
        cout << "4. Bottom-left corner" << endl;
        cout << "\nMake sure to select the straight road going towards north" << endl;
        
        imshow(windowName, currentImage);
        waitKey(0);
        destroyWindow(windowName);
        
        return srcPoints;
    }
    
    Mat correctPerspective(const Mat& image, const vector<Point2f>& srcPts, 
                        const vector<Point2f>& dstPts, Mat& H, Mat& warpedFull) {
        // Compute homography matrix
        H = findHomography(srcPts, dstPts);

        cout << "\nHomography Matrix H:" << endl;
        cout << H << endl;

        // Warp using same size as input (no scaling)
        warpPerspective(image, warpedFull, H, image.size());

        cout << "\nWarped image (pre-crop) created, same size as input: "
            << warpedFull.cols << "x" << warpedFull.rows << endl;

        // --- STEP 1: Auto-trim black borders from warpedFull ---
        Mat gray;
        if (warpedFull.channels() == 3)
            cvtColor(warpedFull, gray, COLOR_BGR2GRAY);
        else
            gray = warpedFull.clone();

        Mat mask;
        threshold(gray, mask, 1, 255, THRESH_BINARY);

        vector<vector<Point>> contours;
        findContours(mask, contours, RETR_EXTERNAL, CHAIN_APPROX_SIMPLE);

        if (!contours.empty()) {
            Rect bbox = boundingRect(contours[0]);
            for (size_t i = 1; i < contours.size(); i++)
                bbox = bbox | boundingRect(contours[i]);

            // Clamp to image bounds
            bbox.x = max(bbox.x, 0);
            bbox.y = max(bbox.y, 0);
            bbox.width = min(bbox.width, warpedFull.cols - bbox.x);
            bbox.height = min(bbox.height, warpedFull.rows - bbox.y);

            cout << "Trimmed pre-crop valid region: (" << bbox.x << "," << bbox.y << ") "
                << "size: " << bbox.width << "x" << bbox.height << endl;

            warpedFull = warpedFull(bbox).clone(); // update pre-crop version
        } else {
            cout << "Warning: Could not detect valid region, keeping full warped image" << endl;
        }

        // --- STEP 2: Normal destination-based cropping (unchanged) ---
        float minX = dstPts[0].x, maxXCrop = dstPts[0].x;
        float minY = dstPts[0].y, maxYCrop = dstPts[0].y;
        for (const auto& pt : dstPts) {
            minX = min(minX, pt.x);
            maxXCrop = max(maxXCrop, pt.x);
            minY = min(minY, pt.y);
            maxYCrop = max(maxYCrop, pt.y);
        }

        int cropX = static_cast<int>(minX);
        int cropY = static_cast<int>(minY);
        int cropWidth = static_cast<int>(maxXCrop - minX);
        int cropHeight = static_cast<int>(maxYCrop - minY);

        if (cropX >= 0 && cropY >= 0 && 
            cropX + cropWidth <= warpedFull.cols && 
            cropY + cropHeight <= warpedFull.rows) {

            Mat cropped = warpedFull(Rect(cropX, cropY, cropWidth, cropHeight)).clone();
            cout << "Final crop (based on dstPts): (" << cropX << "," << cropY << ") "
                << "size: " << cropWidth << "x" << cropHeight << endl;
            return cropped;
        }

        cout << "\nWarning: Could not crop based on destination points, returning pre-crop" << endl;
        return warpedFull.clone();
    }


    
    void displayResults(const Mat& original, const Mat& warpedFull, const Mat& cropped, 
                       const vector<Point2f>& srcPts) {
        // Draw the selected quadrilateral on original
        Mat originalCopy = original.clone();
        
        vector<Point> pts;
        for (const auto& pt : srcPts) {
            pts.push_back(Point(static_cast<int>(pt.x), static_cast<int>(pt.y)));
        }
        
        vector<vector<Point>> contours;
        contours.push_back(pts);
        polylines(originalCopy, contours, true, Scalar(0, 255, 0), 3);
        
        // Convert all to grayscale for consistent display
        Mat warpedFullGray, croppedGray;
        if (warpedFull.channels() == 3) {
            cvtColor(warpedFull, warpedFullGray, COLOR_BGR2GRAY);
        } else {
            warpedFullGray = warpedFull.clone();
        }
        
        if (cropped.channels() == 3) {
            cvtColor(cropped, croppedGray, COLOR_BGR2GRAY);
        } else {
            croppedGray = cropped.clone();
        }
        
        // Resize for display if too large
        int displayHeight = 600;
        
        // Original
        float originalAspect = static_cast<float>(originalCopy.cols) / originalCopy.rows;
        Mat originalDisplay;
        resize(originalCopy, originalDisplay, 
               Size(static_cast<int>(displayHeight * originalAspect), displayHeight));
        
        // Warped (pre-crop)
        float warpedAspect = static_cast<float>(warpedFullGray.cols) / warpedFullGray.rows;
        Mat warpedDisplay;
        resize(warpedFullGray, warpedDisplay, 
               Size(static_cast<int>(displayHeight * warpedAspect), displayHeight));
        
        // Cropped
        float croppedAspect = static_cast<float>(croppedGray.cols) / croppedGray.rows;
        Mat croppedDisplay;
        resize(croppedGray, croppedDisplay, 
               Size(static_cast<int>(displayHeight * croppedAspect), displayHeight));
        
        // Display Step 1: Original with selection
        imshow("Step 1: Original (with selection)", originalDisplay);
        cout << "\n=== Step 1: Original Image ===" << endl;
        cout << "Press any key to see the warped (pre-crop) image..." << endl;
        waitKey(0);
        
        // Display Step 2: Warped (pre-crop)
        imshow("Step 2: Warped (Pre-Crop) - Perspective Corrected", warpedDisplay);
        cout << "\n=== Step 2: Warped (Pre-Crop) ===" << endl;
        cout << "Size: " << warpedFullGray.cols << "x" << warpedFullGray.rows << endl;
        cout << "Press any key to see the final cropped image..." << endl;
        waitKey(0);
        
        // Display Step 3: Final cropped
        imshow("Step 3: Final Cropped Image", croppedDisplay);
        cout << "\n=== Step 3: Final Cropped ===" << endl;
        cout << "Size: " << croppedGray.cols << "x" << croppedGray.rows << endl;
        cout << "Press any key to continue..." << endl;
        waitKey(0);
        
        destroyAllWindows();
    }
    
    Mat processImage(const string& imagePath, const string& outputPath,
                    const vector<Point2f>& dstPts, bool manualSelection = true,
                    const vector<Point2f>& srcPtsManual = vector<Point2f>()) {
        // Load image
        cout << "\nAttempting to load image: " << imagePath << endl;
        cout << "Current working directory check - trying to open file..." << endl;
        
        Mat image = imread(imagePath);
        if (image.empty()) {
            cerr << "\n*** ERROR: Could not load image from " << imagePath << " ***" << endl;
            cerr << "Make sure:" << endl;
            cerr << "  1. The file exists in the current directory" << endl;
            cerr << "  2. You're running from the correct directory" << endl;
            cerr << "  3. The filename is correct (case-sensitive on Unix)" << endl;
            return Mat();
        }
        
        cout << "✓ Image loaded successfully!" << endl;
        cout << "Processing: " << imagePath << endl;
        cout << "Image size: " << image.cols << "x" << image.rows << endl;
        
        // Get source points
        vector<Point2f> srcPts;
        if (manualSelection) {
            srcPts = selectPoints(image);
            if (srcPts.size() != 4) {
                cerr << "Error: Need exactly 4 points!" << endl;
                return Mat();
            }
        } else {
            if (srcPtsManual.empty()) {
                cerr << "Error: srcPtsManual required when manualSelection=false" << endl;
                return Mat();
            }
            srcPts = srcPtsManual;
        }
        
        cout << "\nSource points (selected on original image):" << endl;
        for (size_t i = 0; i < srcPts.size(); i++) {
            cout << "  Point " << (i+1) << ": (" << srcPts[i].x << ", " 
                 << srcPts[i].y << ")" << endl;
        }
        
        cout << "\nDestination points (mapped coordinates):" << endl;
        for (size_t i = 0; i < dstPts.size(); i++) {
            cout << "  Point " << (i+1) << ": (" << dstPts[i].x << ", " 
                 << dstPts[i].y << ")" << endl;
        }
        
        // Correct perspective
        Mat H, warpedFull;
        Mat cropped = correctPerspective(image, srcPts, dstPts, H, warpedFull);
        
        // Convert to grayscale as shown in assignment
        Mat croppedGray;
        cvtColor(cropped, croppedGray, COLOR_BGR2GRAY);
        
        // Save both versions
        string preCropPath = outputPath.substr(0, outputPath.find_last_of('.')) + "_precrop.jpg";
        Mat warpedFullGray;
        cvtColor(warpedFull, warpedFullGray, COLOR_BGR2GRAY);
        imwrite(preCropPath, warpedFullGray);
        cout << "\nSaved pre-cropped (warped) image to: " << preCropPath << endl;
        
        // Save the final cropped image
        imwrite(outputPath, croppedGray);
        cout << "Saved final cropped image to: " << outputPath << endl;
        
        // Display results in steps
        displayResults(image, warpedFull, cropped, srcPts);
        
        return croppedGray;
    }
    
    vector<Point2f> getSrcPoints() const {
        return srcPoints;
    }
};

int main() {
    cout << "======================================================================" << endl;
    cout << "TRAFFIC CAMERA PERSPECTIVE CORRECTION" << endl;
    cout << "======================================================================" << endl;
    
    PerspectiveCorrector corrector;
    
    // Default destination points (as mentioned in assignment)
    vector<Point2f> dstPoints = {
        Point2f(472, 52),   // top-left
        Point2f(800, 52),   // top-right
        Point2f(800, 830),  // bottom-right
        Point2f(472, 830)   // bottom-left
    };
    
    // Process empty.jpg first (to select points)
    cout << "\n======================================================================" << endl;
    cout << "STEP 1: Process empty.jpg" << endl;
    cout << "======================================================================" << endl;
    
    Mat warpedEmpty = corrector.processImage("empty.jpg", "empty_corrected.jpg", 
                                            dstPoints, true);
    
    if (warpedEmpty.empty()) {
        cerr << "Failed to process empty.jpg" << endl;
        return -1;
    }
    
    // Get the source points that were selected
    vector<Point2f> srcPointsSelected = corrector.getSrcPoints();
    
    // Process traffic.jpg with the same source points
    cout << "\n======================================================================" << endl;
    cout << "STEP 2: Process traffic.jpg (using same points)" << endl;
    cout << "======================================================================" << endl;
    
    cout << "\nUse same points for traffic.jpg? (y/n): ";
    char response;
    cin >> response;
    
    Mat warpedTraffic;
    if (response == 'y' || response == 'Y') {
        warpedTraffic = corrector.processImage("traffic.jpg", "traffic_corrected.jpg",
                                              dstPoints, false, srcPointsSelected);
    } else {
        warpedTraffic = corrector.processImage("traffic.jpg", "traffic_corrected.jpg",
                                              dstPoints, true);
    }
    
    cout << "\n======================================================================" << endl;
    cout << "PROCESSING COMPLETE!" << endl;
    cout << "======================================================================" << endl;
    cout << "\nOutput files:" << endl;
    cout << "  - empty_corrected.jpg" << endl;
    cout << "  - traffic_corrected.jpg" << endl;
    
    return 0;
}