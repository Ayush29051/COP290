CXX = g++
CXXFLAGS = -std=c++17 -I/opt/homebrew/include
LDFLAGS = -L/opt/homebrew/lib -lSDL2 -lSDL2_ttf -lSDL2_mixer -lSDL2_net

SERVER_SRC = pacman_server.cpp
CLIENT_SRC = pacman_client.cpp

SERVER_OUT = pacman_server
CLIENT_OUT = pacman_client

all: $(SERVER_OUT) $(CLIENT_OUT)

$(SERVER_OUT): $(SERVER_SRC)
	$(CXX) $(SERVER_SRC) -o $(SERVER_OUT) $(CXXFLAGS) $(LDFLAGS)

$(CLIENT_OUT): $(CLIENT_SRC)
	$(CXX) $(CLIENT_SRC) -o $(CLIENT_OUT) $(CXXFLAGS) $(LDFLAGS)

clean:
	rm -f $(SERVER_OUT) $(CLIENT_OUT)

