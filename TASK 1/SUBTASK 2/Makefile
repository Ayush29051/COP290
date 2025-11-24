CXX = g++
CXXFLAGS = -std=c++11 -Wall
OPENCV_FLAGS = `pkg-config --cflags --libs opencv4`

subtask2: subtask2.cpp
	$(CXX) $(CXXFLAGS) subtask2.cpp -o subtask2 $(OPENCV_FLAGS)

clean:
	rm -f subtask2 out.txt *.png

.PHONY: clean
