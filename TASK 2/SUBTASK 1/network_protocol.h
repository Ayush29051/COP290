// ============================================================================
// network_protocol.h - Shared protocol definitions
// ============================================================================
#ifndef NETWORK_PROTOCOL_H
#define NETWORK_PROTOCOL_H

#include <cstdint>

const uint16_t DEFAULT_PORT = 7890;
const int MAX_DOTS = 500;

enum MessageType : uint8_t {
    MSG_CLIENT_HELLO = 1,
    MSG_SERVER_WELCOME = 2,
    MSG_CLIENT_INPUT = 3,
    MSG_GAME_STATE = 4,
    MSG_HEARTBEAT = 5,
    MSG_START_GAME = 6,
    MSG_DISCONNECT = 7
};

enum NetworkGameState : uint8_t {
    NET_WAITING_FOR_CLIENT = 0,
    NET_PLAYING_INTRO = 1,
    NET_PLAYING = 2,
    NET_DISCONNECTED = 5
};

#pragma pack(push, 1)

struct ClientHelloPacket {
    uint8_t msg_type = MSG_CLIENT_HELLO;
    uint32_t version = 1;
};

struct ServerWelcomePacket {
    uint8_t msg_type = MSG_SERVER_WELCOME;
    bool accepted = true;
};

struct StartGamePacket {
    uint8_t msg_type = MSG_START_GAME;
};

struct DisconnectPacket {
    uint8_t msg_type = MSG_DISCONNECT;
};

struct ClientInputPacket {
    uint8_t msg_type = MSG_CLIENT_INPUT;
    int8_t queued_direction = -1;
    bool teleport_requested = false;
    int16_t teleport_x = 0;
    int16_t teleport_y = 0;
    uint32_t sequence = 0;
};

struct VillainState {
    float px, py;
    int16_t x, y;
    int8_t direction;
    uint8_t villain_index;
};

struct DotPosition {
    int8_t x, y;
};

struct GameStatePacket {
    uint8_t msg_type = MSG_GAME_STATE;
    uint32_t sequence = 0;
    
    // Screen info
    int16_t screen_width, screen_height;
    int16_t cell_size, hud_height;
    int16_t rows, cols;
    
    // Network game state
    uint8_t net_game_state;
    
    // Game state
    uint8_t game_state;
    int16_t level;
    int16_t total_score;
    int16_t apples_collected;
    int16_t shared_teleports;
    
    // Player 1
    float p1_px, p1_py;
    int16_t p1_x, p1_y;
    int8_t p1_direction;
    int16_t p1_score;
    
    // Player 2
    float p2_px, p2_py;
    int16_t p2_x, p2_y;
    int8_t p2_direction;
    int16_t p2_score;
    
    // Villains
    VillainState villains[4];
    
    // Apple
    bool apple_active;
    int16_t apple_x, apple_y;
    
    // Dots
    int16_t num_dots;
    DotPosition dots[MAX_DOTS];
    
    // Maze
    uint8_t maze_walls[400]; // 20x20 max
};

struct HeartbeatPacket {
    uint8_t msg_type = MSG_HEARTBEAT;
    uint32_t timestamp;
};

#pragma pack(pop)

#endif // NETWORK_PROTOCOL_H