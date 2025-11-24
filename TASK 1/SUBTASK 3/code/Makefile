CXX = g++
CXXFLAGS = -std=c++17 -Wall -pthread -O3
OPENCV_FLAGS = `pkg-config --cflags --libs opencv4`

combined_methods: combined_methods.cpp
	$(CXX) $(CXXFLAGS) combined_methods.cpp -o combined_methods $(OPENCV_FLAGS)

clean:
	rm -f method* combined_methods out_*.txt

.PHONY: clean
