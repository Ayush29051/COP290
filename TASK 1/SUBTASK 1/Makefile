CXX = g++
CXXFLAGS = -std=c++17 `pkg-config --cflags opencv4`
LDFLAGS = `pkg-config --libs opencv4`

TARGET = subtask1
SRC = subtask1.cpp

OUTPUTS = \
	empty_corrected.jpg \
	empty_corrected_precrop.jpg \
	traffic_corrected.jpg \
	traffic_corrected_precrop.jpg

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

clean:
	rm -f $(TARGET) $(OUTPUTS)

