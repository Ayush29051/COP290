// pacman_server.cpp
// 2-Player Pacman Server with network support
// Compile: g++ -std=c++17 pacman_server.cpp -lSDL2 -lSDL2_ttf -lSDL2_mixer -lSDL2_net -o pacman_server

#include "network_protocol.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_mixer.h>
#include <SDL2/SDL_net.h>
#include <vector>
#include <queue>
#include <ctime>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <climits>
#include <string>
#include <cstring>

using namespace std;

// ======================= CONFIG ============================
const int SCREEN_WIDTH  = 800;
const int SCREEN_HEIGHT = 600;
const int CELL_SIZE     = 40;
const int HUD_HEIGHT    = 60;
const int ROWS = (SCREEN_HEIGHT - HUD_HEIGHT) / CELL_SIZE;
const int COLS = SCREEN_WIDTH / CELL_SIZE;
const int PADDING = 4;

const float BASE_PLAYER_SPEED_ORIG = CELL_SIZE / 0.20f;
const float BASE_VILLAIN_SPEED_ORIG = CELL_SIZE / (0.15f * 8.0f);
const float POWER_RECHARGE_TIME = 15.0f;
const float APPLE_BREAK_SECONDS = 3.0f;
const float LEVEL_BREAK_SECONDS = 6.0f;
const float INTRO_DURATION = 4.0f;
const float LEVEL_SPEED_MULTIPLIER = 1.15f;
const float APPLE_VILLAIN_INCREASE = 1.10f;
const float INITIAL_SPEED_REDUCTION = 0.8f;
const float VILLAIN_PERSONAL_MULT[4] = {0.5f, 1.0f, 1.0f, 1.5f};

// ======================= STRUCTS ============================
struct Cell { int x, y; bool walls[4] = {true,true,true,true}; };

struct Player {
    int x=0,y=0;
    int score=0;
    int current_direction=1;
    int queued_direction=-1;
    float px=0.0f, py=0.0f;
    int target_cx=0, target_cy=0;
    float vx=0.0f, vy=0.0f;
    bool moving=false;
};

struct Villain {
    int x=0,y=0;
    int current_direction=1;
    float px=0.0f, py=0.0f;
    int target_cx=0, target_cy=0;
    float vx=0.0f, vy=0.0f;
    bool moving=false;
    float personal_multiplier = 1.0f;
    int chase_target = 0;
    SDL_Texture* tex = nullptr;
};

struct Apple { int x=0,y=0; bool active=false; float timer=0.0f; };
enum GameState { PLAYING, APPLE_BREAK, LEVEL_BREAK };

// ======================= GLOBALS ============================
int dx[4] = {0,1,0,-1};
int dy[4] = {-1,0,1,0};

vector<vector<Cell>> grid(ROWS, vector<Cell>(COLS));
vector<vector<int>> distances(ROWS*COLS, vector<int>(ROWS*COLS, -1));
vector<vector<int>> apple_candidates(ROWS*COLS);

Player player1, player2;
vector<Villain> villains;
Apple apple;

vector<vector<bool>> dots;
int remaining_dots = 0;
int total_apples_collected = 0;
int shared_teleports = 7;
float teleport_recharge_timer = 0.0f;

float base_player_speed = BASE_PLAYER_SPEED_ORIG * INITIAL_SPEED_REDUCTION;
float base_villain_speed = BASE_VILLAIN_SPEED_ORIG * INITIAL_SPEED_REDUCTION;
float level_baseline_multiplier = 1.0f;
float apple_villain_multiplier = 1.0f;

float apple_spawn_timer = 0.0f;
int level = 1;
GameState game_state = PLAYING;
NetworkGameState net_state = NET_WAITING_FOR_CLIENT;
Uint32 state_start_ticks = 0;
Uint32 intro_start_ticks = 0;

SDL_Texture* playerTextures[4] = {nullptr};
SDL_Texture* villainTextures[4][4];
SDL_Texture* appleTexture = nullptr;
TTF_Font* fontGlobal = nullptr;

Mix_Chunk* appleSound = nullptr;
Mix_Chunk* teleportSound = nullptr;
Mix_Chunk* gameoverSound = nullptr;
Mix_Chunk* munchSound = nullptr;
Mix_Music* bgMusic = nullptr;
Mix_Music* vulnMusic = nullptr;
Mix_Music* intermissionMusic = nullptr;
Mix_Music* introMusic = nullptr;

// Network
TCPsocket server_socket = nullptr;
TCPsocket client_socket = nullptr;
bool client_connected = false;
bool game_started = false;

// DSU for maze generation
struct DSU {
    vector<int> parent;
    DSU(int n){ parent.resize(n); for(int i=0;i<n;i++) parent[i]=i; }
    int find(int x){ return parent[x]==x?x:(parent[x]=find(parent[x])); }
    void unite(int x,int y){ parent[find(x)] = find(y); }
    bool same(int x,int y){ return find(x)==find(y); }
};

// ======================= MAZE GENERATION ============================
void generateMaze(){
    srand((unsigned)time(0));
    for(int y=0;y<ROWS;y++) for(int x=0;x<COLS;x++){
        grid[y][x].x=x; grid[y][x].y=y;
        for(int i=0;i<4;i++) grid[y][x].walls[i]=true;
    }
    struct Edge{int x1,y1,x2,y2,w;};
    vector<Edge> edges;
    for(int y=0;y<ROWS;y++) for(int x=0;x<COLS;x++){
        if(x+1<COLS) edges.push_back({x,y,x+1,y,rand()});
        if(y+1<ROWS) edges.push_back({x,y,x,y+1,rand()});
    }
    sort(edges.begin(), edges.end(), [](const Edge &a,const Edge &b){ return a.w < b.w; });
    DSU dsu(ROWS*COLS);
    for(auto &e : edges){
        int id1 = e.y1*COLS + e.x1;
        int id2 = e.y2*COLS + e.x2;
        if(!dsu.same(id1,id2)){
            dsu.unite(id1,id2);
            if(e.x1==e.x2){
                if(e.y1<e.y2){ grid[e.y1][e.x1].walls[2]=false; grid[e.y2][e.x2].walls[0]=false; }
                else { grid[e.y2][e.x2].walls[2]=false; grid[e.y1][e.x1].walls[0]=false; }
            } else {
                if(e.x1<e.x2){ grid[e.y1][e.x1].walls[1]=false; grid[e.y2][e.x2].walls[3]=false; }
                else { grid[e.y1][e.x1].walls[3]=false; grid[e.y2][e.x2].walls[1]=false; }
            }
        }
    }
}

vector<pair<int,int>> getNeighbors(int x,int y){
    vector<pair<int,int>> neighbors;
    for(int i=0;i<4;i++){
        if(!grid[y][x].walls[i]){
            int nx=x+dx[i], ny=y+dy[i];
            if(nx>=0 && nx<COLS && ny>=0 && ny<ROWS) neighbors.emplace_back(nx,ny);
        }
    }
    return neighbors;
}

void precomputeDistances(){
    for(int y=0;y<ROWS;y++){
        for(int x=0;x<COLS;x++){
            vector<int> dist(ROWS*COLS, -1);
            queue<pair<int,int>> q;
            int start = y*COLS + x;
            dist[start] = 0;
            q.push({x,y});
            while(!q.empty()){
                auto [cx,cy] = q.front(); q.pop();
                int cid = cy*COLS + cx;
                for(auto [nx,ny] : getNeighbors(cx,cy)){
                    int nid = ny*COLS + nx;
                    if(dist[nid] == -1){
                        dist[nid] = dist[cid] + 1;
                        q.push({nx,ny});
                    }
                }
            }
            distances[start] = move(dist);
        }
    }
}

void precomputeAppleCells(){
    apple_candidates.assign(ROWS*COLS, {});
    for(int vcell=0; vcell<ROWS*COLS; vcell++){
        for(int c=0;c<ROWS*COLS;c++){
            if(distances[vcell][c] >= 10 && distances[vcell][c] <= 15)
                apple_candidates[vcell].push_back(c);
        }
    }
}

void initDots(){
    dots.assign(ROWS, vector<bool>(COLS,true));
    remaining_dots = ROWS*COLS;
    dots[player1.y][player1.x] = false; remaining_dots--; 
    dots[player2.y][player2.x] = false; remaining_dots--; 
    for(auto &v : villains){
         dots[v.y][v.x] = false; remaining_dots--; 
    }
}

bool canMoveGrid(int cx,int cy,int dir){
    int nx = cx + dx[dir], ny = cy + dy[dir];
    if(nx<0 || nx>=COLS || ny<0 || ny>=ROWS) return false;
    if(grid[cy][cx].walls[dir]) return false;
    return true;
}

pair<int,int> findNearestWalkableCellFromPixel(float px, float py){
    int cx = (int)round(px / (float)CELL_SIZE);
    int cy = (int)round(py / (float)CELL_SIZE);

    // Clamp so it doesn't go out of bounds
    cx = max(0, min(COLS - 1, cx));
    cy = max(0, min(ROWS - 1, cy));

    return {cx, cy};
}


pair<int,int> nearestDirectionTowardPlayer(int vx_cell, int vy_cell, Player &target_player){
    pair<int,int> best = {vx_cell, vy_cell};
    int bestDist = INT_MAX;
    int pid = target_player.y * COLS + target_player.x;
    for(auto [nx,ny] : getNeighbors(vx_cell,vy_cell)){
        int nid = ny*COLS + nx;
        int d = distances[nid][pid];
        if(d >= 0 && d < bestDist){
            bestDist = d;
            best = {nx,ny};
        }
    }
    return best;
}

void spawnApple(){
    int vid = villains[0].y*COLS + villains[0].x;
    if(vid < 0 || vid >= (int)apple_candidates.size()) return;
    if(apple_candidates[vid].empty()) return;
    int cid = apple_candidates[vid][ rand() % apple_candidates[vid].size() ];
    apple.x = cid % COLS;
    apple.y = cid / COLS;
    apple.active = true;
    apple.timer = 0.0f;
}

inline void snapPlayerToCell(Player &p, int cx,int cy){
    p.x = cx; p.y = cy;
    p.px = cx * (float)CELL_SIZE;
    p.py = cy * (float)CELL_SIZE;
    p.moving = false;
    p.vx = p.vy = 0.0f;
}

inline void snapVillainToCellInt(int vi, int cx,int cy){
    villains[vi].x = cx; villains[vi].y = cy;
    villains[vi].px = cx * (float)CELL_SIZE;
    villains[vi].py = cy * (float)CELL_SIZE;
    villains[vi].moving = false;
    villains[vi].vx = villains[vi].vy = 0.0f;
}

void drawMaze(SDL_Renderer* renderer){
    SDL_SetRenderDrawColor(renderer,0,0,255,255);
    for(int y=0;y<ROWS;y++){
        for(int x=0;x<COLS;x++){
            int baseX = x*CELL_SIZE;
            int baseY = HUD_HEIGHT + y*CELL_SIZE;
            if(grid[y][x].walls[0]) SDL_RenderDrawLine(renderer, baseX, baseY, baseX + CELL_SIZE, baseY);
            if(grid[y][x].walls[1]) SDL_RenderDrawLine(renderer, baseX + CELL_SIZE, baseY, baseX + CELL_SIZE, baseY + CELL_SIZE);
            if(grid[y][x].walls[2]) SDL_RenderDrawLine(renderer, baseX, baseY + CELL_SIZE, baseX + CELL_SIZE, baseY + CELL_SIZE);
            if(grid[y][x].walls[3]) SDL_RenderDrawLine(renderer, baseX, baseY, baseX, baseY + CELL_SIZE);
        }
    }
}

SDL_Texture* makeRenderTargetCopy(SDL_Renderer* renderer, SDL_Texture* src, double angle, SDL_RendererFlip flip){
    SDL_Texture* target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, CELL_SIZE, CELL_SIZE);
    if(!target) return nullptr;
    SDL_SetTextureBlendMode(target, SDL_BLENDMODE_BLEND);
    SDL_SetRenderTarget(renderer, target);
    SDL_SetRenderDrawColor(renderer,0,0,0,0);
    SDL_RenderClear(renderer);
    SDL_Rect dst = {0,0,CELL_SIZE,CELL_SIZE};
    SDL_RenderCopyEx(renderer, src, nullptr, &dst, angle, nullptr, flip);
    SDL_SetRenderTarget(renderer, nullptr);
    return target;
}

void playMunch(){ if(munchSound) Mix_PlayChannel(-1, munchSound, 0); }

void collectAtPlayerCell(Player &p){
    if(dots[p.y][p.x]){
        dots[p.y][p.x] = false;
        remaining_dots--;
        p.score++;
        playMunch();
    }
    if(apple.active && p.x == apple.x && p.y == apple.y){
        p.score++;
        total_apples_collected++;
        apple.active = false;
        apple.timer = 0.0f;
        if(appleSound) Mix_PlayChannel(-1, appleSound, 0);
        cout<<"Apple collected! Total apples: "<<total_apples_collected<<"\n";
        apple_villain_multiplier *= APPLE_VILLAIN_INCREASE;
        
        generateMaze();
        precomputeDistances();
        precomputeAppleCells();
        
        pair<int,int> p1cell = findNearestWalkableCellFromPixel(player1.px, player1.py);
        snapPlayerToCell(player1, p1cell.first, p1cell.second);
        pair<int,int> p2cell = findNearestWalkableCellFromPixel(player2.px, player2.py);
        snapPlayerToCell(player2, p2cell.first, p2cell.second);
        
        for(int vi=0; vi<(int)villains.size(); ++vi){
            pair<int,int> vcell = findNearestWalkableCellFromPixel(villains[vi].px, villains[vi].py);
            snapVillainToCellInt(vi, vcell.first, vcell.second);
        }
        
        game_state = APPLE_BREAK;
        state_start_ticks = SDL_GetTicks();
        if(vulnMusic){
            Mix_HaltMusic();
            Mix_PlayMusic(vulnMusic, -1);
        }
    }
}

void respawnAllNearCurrent(){
    pair<int,int> p1cell = findNearestWalkableCellFromPixel(player1.px, player1.py);
    snapPlayerToCell(player1, p1cell.first, p1cell.second);
    pair<int,int> p2cell = findNearestWalkableCellFromPixel(player2.px, player2.py);
    snapPlayerToCell(player2, p2cell.first, p2cell.second);
    for(int vi=0; vi<(int)villains.size(); ++vi){
        pair<int,int> vcell = findNearestWalkableCellFromPixel(villains[vi].px, villains[vi].py);
        snapVillainToCellInt(vi, vcell.first, vcell.second);
    }
}

void endGameWithError(const string &message){
    cout << message << "\n";
    if(gameoverSound) Mix_PlayChannel(-1, gameoverSound, 0);
    net_state = NET_DISCONNECTED;
    if(client_socket){
        GameStatePacket dc;
        dc.msg_type=MSG_DISCONNECT;
        SDLNet_TCP_Send(client_socket, &dc, sizeof(dc));
        SDLNet_TCP_Close(client_socket);
        client_socket = nullptr;
    }
    client_connected = false;
}

// ======================= NETWORK FUNCTIONS ============================
void initNetwork(){
    if(SDLNet_Init() < 0){
        cerr << "SDLNet_Init failed: " << SDLNet_GetError() << "\n";
        exit(1);
    }
    
    IPaddress ip;
    if(SDLNet_ResolveHost(&ip, nullptr, DEFAULT_PORT) < 0){
        cerr << "SDLNet_ResolveHost failed: " << SDLNet_GetError() << "\n";
        exit(1);
    }
    
    server_socket = SDLNet_TCP_Open(&ip);
    if(!server_socket){
        cerr << "SDLNet_TCP_Open failed: " << SDLNet_GetError() << "\n";
        exit(1);
    }
    
    cout << "Server listening on port " << DEFAULT_PORT << "...\n";
}



ClientInputPacket receiveClientInput(){
    ClientInputPacket input;
    input.queued_direction = -1;
    input.teleport_requested = false;
    
    if(!client_connected) return input;
    
    int received = SDLNet_TCP_Recv(client_socket, &input, sizeof(input));
    if(received <= 0){
        endGameWithError("Client disconnected - Network error");
    }
    return input;
}

void sendGameState(){
    if(!client_connected) return;
    
    GameStatePacket state;
    state.screen_width = SCREEN_WIDTH;
    state.screen_height = SCREEN_HEIGHT;
    state.cell_size = CELL_SIZE;
    state.hud_height = HUD_HEIGHT;
    state.rows = ROWS;
    state.cols = COLS;
    state.net_game_state = (uint8_t)net_state;
    state.game_state = (uint8_t)game_state;
    state.level = level;
    state.total_score = player1.score + player2.score;
    state.apples_collected = total_apples_collected;
    state.shared_teleports = shared_teleports;
    
    state.p1_px = player1.px; state.p1_py = player1.py;
    state.p1_x = player1.x; state.p1_y = player1.y;
    state.p1_direction = player1.current_direction;
    state.p1_score = player1.score;
    
    state.p2_px = player2.px; state.p2_py = player2.py;
    state.p2_x = player2.x; state.p2_y = player2.y;
    state.p2_direction = player2.current_direction;
    state.p2_score = player2.score;
    
    for(int i=0; i<4; i++){
        state.villains[i].px = villains[i].px;
        state.villains[i].py = villains[i].py;
        state.villains[i].x = villains[i].x;
        state.villains[i].y = villains[i].y;
        state.villains[i].direction = villains[i].current_direction;
        state.villains[i].villain_index = i;
    }
    
    state.apple_active = apple.active;
    state.apple_x = apple.x;
    state.apple_y = apple.y;
    
    state.num_dots = 0;
    for(int y=0; y<ROWS; y++){
        for(int x=0; x<COLS; x++){
            if(dots[y][x] && state.num_dots < MAX_DOTS){
                state.dots[state.num_dots].x = x;
                state.dots[state.num_dots].y = y;
                state.num_dots++;
            }
        }
    }
    
    for(int y=0; y<ROWS; y++){
        for(int x=0; x<COLS; x++){
            int idx = y * COLS + x;
            if(idx < 400){
                uint8_t walls = 0;
                if(grid[y][x].walls[0]) walls |= (1 << 0);
                if(grid[y][x].walls[1]) walls |= (1 << 1);
                if(grid[y][x].walls[2]) walls |= (1 << 2);
                if(grid[y][x].walls[3]) walls |= (1 << 3);
                state.maze_walls[idx] = walls;
            }
        }
    }
    
    int sent = SDLNet_TCP_Send(client_socket, &state, sizeof(state));
    if(sent < (int)sizeof(state)){
        endGameWithError("Failed to send game state - Network error");
    }
}

void checkForClient(){
    if(client_connected) return;
    
    TCPsocket new_client = SDLNet_TCP_Accept(server_socket);
    if(new_client){
        cout << "Client connected!\n";
        client_socket = new_client;
        client_connected = true;
        
        ServerWelcomePacket welcome;
        SDLNet_TCP_Send(client_socket, &welcome, sizeof(welcome));
        
        // Start intro
        net_state = NET_PLAYING_INTRO;
        intro_start_ticks = SDL_GetTicks();
        if(introMusic){
            Mix_HaltMusic();
            Mix_PlayMusic(introMusic, -1);
        }
        
        StartGamePacket start;
        SDLNet_TCP_Send(client_socket, &start, sizeof(start));

        sendGameState();
    }
}

// ======================= MAIN ============================
int main(int argc, char* argv[]){
    if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0){
        cerr << "SDL_Init failure: " << SDL_GetError() << "\n";
        return -1;
    }
    if(TTF_Init() != 0){ cerr << "TTF_Init failed\n"; }
    if(Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0){ cerr << "Mix_OpenAudio failed\n"; }

    initNetwork();

    SDL_Window* window = SDL_CreateWindow("2D Pacman Server - P1", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_SHOWN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if(!renderer){ cerr<<"Renderer failed\n"; return -1; }

    fontGlobal = TTF_OpenFont("/System/Library/Fonts/Supplemental/Arial.ttf", 24);
    if(!fontGlobal) fontGlobal = TTF_OpenFont("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 24);
    if(!fontGlobal){ cerr<<"Failed to load any font\n"; return -1; }

    SDL_Surface* surf = SDL_LoadBMP("images/player.bmp");
    if(!surf){ cerr<<"Failed to load player.bmp\n"; return -1; }
    SDL_Texture* playerOrig = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_FreeSurface(surf);

    SDL_Texture* villainOrigs[4];
    for(int i=0; i<4; i++){
        string filename = "images/villain" + to_string(i % 3) + ".bmp";
        SDL_Surface* vsurf = SDL_LoadBMP(filename.c_str());
        if(!vsurf){ cerr<<"Failed to load "<<filename<<"\n"; return -1; }
        villainOrigs[i] = SDL_CreateTextureFromSurface(renderer, vsurf);
        SDL_FreeSurface(vsurf);
    }

    surf = SDL_LoadBMP("images/apple.bmp");
    if(!surf){ cerr<<"Failed to load apple.bmp\n"; return -1; }
    appleTexture = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_FreeSurface(surf);

    playerTextures[1] = playerOrig;
    playerTextures[3] = makeRenderTargetCopy(renderer, playerOrig, 0.0, SDL_FLIP_HORIZONTAL);
    playerTextures[0] = makeRenderTargetCopy(renderer, playerOrig, -90.0, SDL_FLIP_NONE);
    playerTextures[2] = makeRenderTargetCopy(renderer, playerOrig, 90.0, SDL_FLIP_NONE);

    for(int vi=0; vi<4; vi++){
        villainTextures[vi][1] = villainOrigs[vi];
        villainTextures[vi][3] = makeRenderTargetCopy(renderer, villainOrigs[vi], 0.0, SDL_FLIP_HORIZONTAL);
        villainTextures[vi][0] = makeRenderTargetCopy(renderer, villainOrigs[vi], -90.0, SDL_FLIP_NONE);
        villainTextures[vi][2] = makeRenderTargetCopy(renderer, villainOrigs[vi], 90.0, SDL_FLIP_NONE);
    }

    appleSound = Mix_LoadWAV("sounds/apple.wav");
    teleportSound = Mix_LoadWAV("sounds/teleport.wav");
    gameoverSound = Mix_LoadWAV("sounds/gameover.wav");
    munchSound = Mix_LoadWAV("sounds/munch_a.wav");
    bgMusic = Mix_LoadMUS("sounds/bgmusic.wav");
    vulnMusic = Mix_LoadMUS("sounds/vuln.wav");
    intermissionMusic = Mix_LoadMUS("sounds/intermission.wav");
    introMusic = Mix_LoadMUS("sounds/intro.wav");

    generateMaze();
    precomputeDistances();
    precomputeAppleCells();

    villains.clear();
    villains.resize(4);
    villains[0].x = 0; villains[0].y = ROWS-1; villains[0].current_direction = 1;
    villains[0].personal_multiplier = VILLAIN_PERSONAL_MULT[0]; villains[0].chase_target = 0;
    villains[0].tex = villainTextures[0][1];
    
    villains[1].x = COLS-1; villains[1].y = 0; villains[1].current_direction = 1;
    villains[1].personal_multiplier = VILLAIN_PERSONAL_MULT[1]; villains[1].chase_target = 0;
    villains[1].tex = villainTextures[1][1];
    
    villains[2].x = 0; villains[2].y = ROWS-1; villains[2].current_direction = 1;
    villains[2].personal_multiplier = VILLAIN_PERSONAL_MULT[2]; villains[2].chase_target = 1;
    villains[2].tex = villainTextures[2][1];
    
    villains[3].x = COLS-1; villains[3].y = 0; villains[3].current_direction = 1;
    villains[3].personal_multiplier = VILLAIN_PERSONAL_MULT[3]; villains[3].chase_target = 1;
    villains[3].tex = villainTextures[3][1];

    player1.x = 0; player1.y = 0; player1.current_direction = 1;
    snapPlayerToCell(player1, player1.x, player1.y);
    
    player2.x = COLS-1; player2.y = ROWS-1; player2.current_direction = 3;
    snapPlayerToCell(player2, player2.x, player2.y);
    
    for(int i=0;i<4;i++) snapVillainToCellInt(i, villains[i].x, villains[i].y);

    initDots();

    bool running = true;
    Uint32 last_time = SDL_GetTicks();

    cout << "Waiting for client to connect...\n";
    
    while(running){
        checkForClient();
        
        Uint32 current_time = SDL_GetTicks();
        float deltaTime = (current_time - last_time) / 1000.0f;
        last_time = current_time;

        // Check for intro completion
        if(net_state == NET_PLAYING_INTRO){
            Uint32 intro_elapsed = SDL_GetTicks() - intro_start_ticks;
            if(intro_elapsed >= (Uint32)(INTRO_DURATION * 1000.0f)){
                net_state = NET_PLAYING;
                game_state = PLAYING;
                game_started = true;
                if(introMusic) Mix_HaltMusic();
                if(bgMusic) Mix_PlayMusic(bgMusic, -1);
                cout << "Game started!\n";
            }
            else{
                // Show intro screen
                SDL_SetRenderDrawColor(renderer, 0,0,0,255);
                SDL_RenderClear(renderer);
                SDL_Color cyan = {0,255,255,255};
                SDL_Surface* introSurf = TTF_RenderText_Solid(fontGlobal, "GET READY!", cyan);
                SDL_Texture* introTex = SDL_CreateTextureFromSurface(renderer, introSurf);
                SDL_Rect introRect = { SCREEN_WIDTH/2 - introSurf->w/2, SCREEN_HEIGHT/2 - introSurf->h/2, introSurf->w, introSurf->h };
                SDL_FreeSurface(introSurf);
                SDL_RenderCopy(renderer, introTex, NULL, &introRect);
                SDL_DestroyTexture(introTex);
                SDL_RenderPresent(renderer);
                SDL_Delay(16);
                continue;
            }
        }

        float effective_player_speed = base_player_speed * level_baseline_multiplier;
        float base_villain_effective = base_villain_speed * level_baseline_multiplier * apple_villain_multiplier;

        // Get input from server player (player1) - only if game started
        SDL_Event event;
        while(SDL_PollEvent(&event)){
            if(event.type == SDL_QUIT){ running = false; break; }
            if(event.type == SDL_KEYDOWN && game_started && net_state == NET_PLAYING && game_state == PLAYING){
                if(event.key.keysym.sym == SDLK_UP) player1.queued_direction = 0;
                if(event.key.keysym.sym == SDLK_RIGHT) player1.queued_direction = 1;
                if(event.key.keysym.sym == SDLK_DOWN) player1.queued_direction = 2;
                if(event.key.keysym.sym == SDLK_LEFT) player1.queued_direction = 3;
            }
            if(event.type == SDL_MOUSEBUTTONDOWN && game_started && net_state == NET_PLAYING && game_state == PLAYING && shared_teleports > 0){
                if(event.button.y < HUD_HEIGHT) continue;
                int mx = event.button.x / CELL_SIZE;
                int my = (event.button.y - HUD_HEIGHT) / CELL_SIZE;
                mx = max(0, min(COLS-1, mx));
                my = max(0, min(ROWS-1, my));

                player1.x = mx; player1.y = my;
                snapPlayerToCell(player1, player1.x, player1.y);
                shared_teleports--;
                teleport_recharge_timer = 0.0f;
                player1.current_direction = 1;
                player1.queued_direction = -1;
                if(teleportSound) Mix_PlayChannel(-1, teleportSound, 0);
                collectAtPlayerCell(player1);
            }
        }

        // Get input from client player (player2) - only if game started
        if(client_connected && game_started){
            ClientInputPacket client_input = receiveClientInput();
            if(net_state == NET_PLAYING && game_state == PLAYING){
                if(client_input.queued_direction >= 0){
                    player2.queued_direction = client_input.queued_direction;
                }
                if(client_input.teleport_requested && shared_teleports > 0){
                    int mx = client_input.teleport_x;
                    int my = client_input.teleport_y;
                    mx = max(0, min(COLS-1, mx));
                    my = max(0, min(ROWS-1, my));
                    player2.x = mx; player2.y = my;
                    snapPlayerToCell(player2, player2.x, player2.y);
                    shared_teleports--;
                    teleport_recharge_timer = 0.0f;
                    player2.current_direction = 1;
                    player2.queued_direction = -1;
                    if(teleportSound) Mix_PlayChannel(-1, teleportSound, 0);
                    collectAtPlayerCell(player2);
                }
            }
        }

        // Update break states
        if(game_started && net_state == NET_PLAYING){
            if(game_state == APPLE_BREAK){
                Uint32 elapsed = SDL_GetTicks() - state_start_ticks;
                if(elapsed >= (Uint32)(APPLE_BREAK_SECONDS * 1000.0f)){
                    if(vulnMusic) Mix_HaltMusic();
                    if(bgMusic) Mix_PlayMusic(bgMusic, -1);
                    game_state = PLAYING;
                }
            } else if(game_state == LEVEL_BREAK){
                Uint32 elapsed = SDL_GetTicks() - state_start_ticks;
                if(elapsed >= (Uint32)(LEVEL_BREAK_SECONDS * 1000.0f)){
                    if(intermissionMusic) Mix_HaltMusic();
                    if(bgMusic) Mix_PlayMusic(bgMusic, -1);
                    game_state = PLAYING;
                }
            }

            if(game_state == PLAYING){
                // Update player1
                if(!player1.moving){
                    int decision_dir = player1.current_direction;
                    if(player1.queued_direction != -1 && canMoveGrid(player1.x, player1.y, player1.queued_direction)){
                        decision_dir = player1.queued_direction;
                    } else {
                        if(player1.current_direction != -1 && !canMoveGrid(player1.x, player1.y, player1.current_direction)){
                            decision_dir = -1;
                        }
                    }
                    if(decision_dir != -1 && canMoveGrid(player1.x, player1.y, decision_dir)){
                        player1.current_direction = decision_dir;
                        player1.queued_direction = -1;
                        int nx = player1.x + dx[player1.current_direction];
                        int ny = player1.y + dy[player1.current_direction];
                        player1.target_cx = nx; player1.target_cy = ny;
                        player1.moving = true;
                        player1.vx = dx[player1.current_direction] * effective_player_speed;
                        player1.vy = dy[player1.current_direction] * effective_player_speed;
                    } else {
                        player1.moving = false;
                        player1.vx = player1.vy = 0.0f;
                    }
                } else {
                    player1.px += player1.vx * deltaTime;
                    player1.py += player1.vy * deltaTime;
                    float target_px = player1.target_cx * (float)CELL_SIZE;
                    float target_py = player1.target_cy * (float)CELL_SIZE;
                    float dx_rem = target_px - player1.px;
                    float dy_rem = target_py - player1.py;
                    if(fabs(dx_rem) <= fabs(player1.vx * deltaTime) + 0.5f &&
                       fabs(dy_rem) <= fabs(player1.vy * deltaTime) + 0.5f){
                        snapPlayerToCell(player1, player1.target_cx, player1.target_cy);
                        collectAtPlayerCell(player1);
                        
                        for(int vi=0; vi<4; ++vi){
                            if(player1.x == villains[vi].x && player1.y == villains[vi].y){
                                endGameWithError("Game Over! Player 1 caught by villain.");
                                running = false;
                                break;
                            }
                        }
                    }
                }

                // Update player2
                if(!player2.moving){
                    int decision_dir = player2.current_direction;
                    if(player2.queued_direction != -1 && canMoveGrid(player2.x, player2.y, player2.queued_direction)){
                        decision_dir = player2.queued_direction;
                    } else {
                        if(player2.current_direction != -1 && !canMoveGrid(player2.x, player2.y, player2.current_direction)){
                            decision_dir = -1;
                        }
                    }
                    if(decision_dir != -1 && canMoveGrid(player2.x, player2.y, decision_dir)){
                        player2.current_direction = decision_dir;
                        player2.queued_direction = -1;
                        int nx = player2.x + dx[player2.current_direction];
                        int ny = player2.y + dy[player2.current_direction];
                        player2.target_cx = nx; player2.target_cy = ny;
                        player2.moving = true;
                        player2.vx = dx[player2.current_direction] * effective_player_speed;
                        player2.vy = dy[player2.current_direction] * effective_player_speed;
                    } else {
                        player2.moving = false;
                        player2.vx = player2.vy = 0.0f;
                    }
                } else {
                    player2.px += player2.vx * deltaTime;
                    player2.py += player2.vy * deltaTime;
                    float target_px = player2.target_cx * (float)CELL_SIZE;
                    float target_py = player2.target_cy * (float)CELL_SIZE;
                    float dx_rem = target_px - player2.px;
                    float dy_rem = target_py - player2.py;
                    if(fabs(dx_rem) <= fabs(player2.vx * deltaTime) + 0.5f &&
                       fabs(dy_rem) <= fabs(player2.vy * deltaTime) + 0.5f){
                        snapPlayerToCell(player2, player2.target_cx, player2.target_cy);
                        collectAtPlayerCell(player2);
                        
                        for(int vi=0; vi<4; ++vi){
                            if(player2.x == villains[vi].x && player2.y == villains[vi].y){
                                endGameWithError("Game Over! Player 2 caught by villain.");
                                running = false;
                                break;
                            }
                        }
                    }
                }

                // Update villains
                for(int vi=0; vi<4; ++vi){
                    Villain &v = villains[vi];
                    Player &target = (v.chase_target == 0) ? player1 : player2;
                    float v_speed = base_villain_effective * v.personal_multiplier;
                    
                    if(!v.moving){
                        auto [nx, ny] = nearestDirectionTowardPlayer(v.x, v.y, target);
                        int chosen = -1;
                        for(int d=0; d<4; ++d){
                            if(v.x + dx[d] == nx && v.y + dy[d] == ny){ chosen = d; break; }
                        }
                        v.current_direction = chosen;
                        v.target_cx = nx; v.target_cy = ny;
                        v.moving = true;
                        v.vx = dx[v.current_direction] * v_speed;
                        v.vy = dy[v.current_direction] * v_speed;
                        
                        
                    } else {
                        v.px += v.vx * deltaTime;
                        v.py += v.vy * deltaTime;
                        float tpx = v.target_cx * (float)CELL_SIZE;
                        float tpy = v.target_cy * (float)CELL_SIZE;
                        float dx_rem = tpx - v.px;
                        float dy_rem = tpy - v.py;
                        if(fabs(dx_rem) <= fabs(v.vx * deltaTime) + 0.5f &&
                           fabs(dy_rem) <= fabs(v.vy * deltaTime) + 0.5f){
                            snapVillainToCellInt(vi, v.target_cx, v.target_cy);
                            
                            if((player1.x == v.x && player1.y == v.y) || (player2.x == v.x && player2.y == v.y)){
                                endGameWithError("Game Over! Player caught by villain.");
                                running = false;
                                break;
                            }
                        }
                    }
                }

                // Apple spawn
                apple_spawn_timer += deltaTime;
                if(!apple.active && apple_spawn_timer >= 10.0f){
                    spawnApple();
                    apple_spawn_timer = 0.0f;
                }
                else if(apple.active){
                    apple.timer += deltaTime;
                    if(apple.timer >= 5.0f) apple.active = false;
                }

                // Teleport recharge
                if(shared_teleports < 7){
                    teleport_recharge_timer += deltaTime;
                    if(teleport_recharge_timer >= POWER_RECHARGE_TIME){
                        shared_teleports++;
                        teleport_recharge_timer = 0.0f;
                    }
                } else {
                    teleport_recharge_timer = 0.0f;
                }

                // Level completion
                if(remaining_dots <= 0 && total_apples_collected >= 5){
                    game_state = LEVEL_BREAK;
                    state_start_ticks = SDL_GetTicks();
                    if(intermissionMusic){
                        Mix_HaltMusic();
                        Mix_PlayMusic(intermissionMusic, -1);
                    }
                    level++;
                    level_baseline_multiplier *= LEVEL_SPEED_MULTIPLIER;
                    generateMaze();
                    precomputeDistances();
                    precomputeAppleCells();
                    initDots();
                    apple.active = false; apple.timer = 0.0f; apple_spawn_timer = 0.0f;
                    total_apples_collected = 0;
                    respawnAllNearCurrent();
                    cout<<"LEVEL UP! New level "<<level<<"\n";
                }
            }
        }

        // Send game state to client
        sendGameState();

        if(net_state == NET_DISCONNECTED){
            running = false;
        }

        // ================= RENDER (Server view) =================
        SDL_SetRenderDrawColor(renderer, 0,0,0,255);
        SDL_RenderClear(renderer);

        if(net_state == NET_WAITING_FOR_CLIENT){
            // Show waiting screen
            SDL_Color white = {255,255,255,255};
            SDL_Surface* waitSurf = TTF_RenderText_Solid(fontGlobal, "WAITING FOR CLIENT...", white);
            SDL_Texture* waitTex = SDL_CreateTextureFromSurface(renderer, waitSurf);
            SDL_Rect waitRect = { SCREEN_WIDTH/2 - waitSurf->w/2, SCREEN_HEIGHT/2 - waitSurf->h/2, waitSurf->w, waitSurf->h };
            SDL_FreeSurface(waitSurf);
            SDL_RenderCopy(renderer, waitTex, NULL, &waitRect);
            SDL_DestroyTexture(waitTex);
        } else if(net_state == NET_DISCONNECTED){
            // Show disconnected screen
            SDL_Color red = {255,0,0,255};
            SDL_Surface* dcSurf = TTF_RenderText_Solid(fontGlobal, "GAME OVER", red);
            SDL_Texture* dcTex = SDL_CreateTextureFromSurface(renderer, dcSurf);
            SDL_Rect dcRect = { SCREEN_WIDTH/2 - dcSurf->w/2, SCREEN_HEIGHT/2 - dcSurf->h/2, dcSurf->w, dcSurf->h };
            SDL_FreeSurface(dcSurf);
            SDL_RenderCopy(renderer, dcTex, NULL, &dcRect);
            SDL_DestroyTexture(dcTex);
            SDL_RenderPresent(renderer);
            SDL_Delay(2000);

        } else {
            // Normal game rendering
            drawMaze(renderer);

            // Dots
            SDL_SetRenderDrawColor(renderer, 255,255,0,255);
            for(int y=0;y<ROWS;y++){
                for(int x=0;x<COLS;x++){
                    if(dots[y][x]){
                        SDL_Rect r = { x*CELL_SIZE + CELL_SIZE/2 - 4, HUD_HEIGHT + y*CELL_SIZE + CELL_SIZE/2 - 4, 8, 8 };
                        SDL_RenderFillRect(renderer, &r);
                    }
                }
            }

            // Apple
            if(apple.active){
                SDL_Rect arect = { apple.x * CELL_SIZE + PADDING, apple.y * CELL_SIZE + PADDING + HUD_HEIGHT, CELL_SIZE - 2*PADDING, CELL_SIZE - 2*PADDING };
                SDL_RenderCopy(renderer, appleTexture, NULL, &arect);
            }

            // Player 1 (green tint)
            int p1dir = (player1.current_direction >= 0) ? player1.current_direction : 1;
            SDL_Rect p1rect = { (int)player1.px + PADDING, (int)player1.py + PADDING + HUD_HEIGHT, CELL_SIZE - 2*PADDING, CELL_SIZE - 2*PADDING };
            SDL_SetTextureColorMod(playerTextures[p1dir], 100, 255, 100);
            SDL_RenderCopy(renderer, playerTextures[p1dir], NULL, &p1rect);
            SDL_SetTextureColorMod(playerTextures[p1dir], 255, 255, 255);

            // Player 2 (golden tint)
            int p2dir = (player2.current_direction >= 0) ? player2.current_direction : 1;
            SDL_Rect p2rect = { (int)player2.px + PADDING, (int)player2.py + PADDING + HUD_HEIGHT, CELL_SIZE - 2*PADDING, CELL_SIZE - 2*PADDING };
            SDL_SetTextureColorMod(playerTextures[p2dir], 255, 220, 50);
            SDL_RenderCopy(renderer, playerTextures[p2dir], NULL, &p2rect);
            SDL_SetTextureColorMod(playerTextures[p2dir], 255, 255, 255);

            // Villains
            for(int vi=0; vi<4; ++vi){
                int vdir = (villains[vi].current_direction >= 0) ? villains[vi].current_direction : 1;
                SDL_Texture* vtex = villainTextures[vi][vdir];
                SDL_Rect vrect = { (int)villains[vi].px + PADDING, (int)villains[vi].py + PADDING + HUD_HEIGHT, CELL_SIZE - 2*PADDING, CELL_SIZE - 2*PADDING };
                SDL_RenderCopy(renderer, vtex, NULL, &vrect);
            }

            // HUD
            SDL_Rect hudBg = {0, 0, SCREEN_WIDTH, HUD_HEIGHT};
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 200);
            SDL_RenderFillRect(renderer, &hudBg);

            SDL_Color white = {255,255,255,255};
            string score_text = "Total: " + to_string(player1.score + player2.score) + " (P1:" + to_string(player1.score) + " P2:" + to_string(player2.score) + ")";
            SDL_Surface* scoreSurf = TTF_RenderText_Solid(fontGlobal, score_text.c_str(), white);
            SDL_Texture* scoreTex = SDL_CreateTextureFromSurface(renderer, scoreSurf);
            SDL_Rect scoreRect = {10, (HUD_HEIGHT - scoreSurf->h)/2, scoreSurf->w, scoreSurf->h};
            SDL_FreeSurface(scoreSurf);
            SDL_RenderCopy(renderer, scoreTex, NULL, &scoreRect);
            SDL_DestroyTexture(scoreTex);

            string level_text = "Lv:" + to_string(level);
            SDL_Surface* levelSurf = TTF_RenderText_Solid(fontGlobal, level_text.c_str(), white);
            SDL_Texture* levelTex = SDL_CreateTextureFromSurface(renderer, levelSurf);
            SDL_Rect levelRect = { 450, (HUD_HEIGHT - levelSurf->h)/2, levelSurf->w, levelSurf->h };
            SDL_FreeSurface(levelSurf);
            SDL_RenderCopy(renderer, levelTex, NULL, &levelRect);
            SDL_DestroyTexture(levelTex);

            string gems_text = "Gems:" + to_string(total_apples_collected) + "/5";
            SDL_Surface* gemsSurf = TTF_RenderText_Solid(fontGlobal, gems_text.c_str(), white);
            SDL_Texture* gemsTex = SDL_CreateTextureFromSurface(renderer, gemsSurf);
            SDL_Rect gemsRect = { 520, (HUD_HEIGHT - gemsSurf->h)/2, gemsSurf->w, gemsSurf->h };
            SDL_FreeSurface(gemsSurf);
            SDL_RenderCopy(renderer, gemsTex, NULL, &gemsRect);
            SDL_DestroyTexture(gemsTex);

            // Teleport indicator with bars
            string tp_text = "TP:";
            SDL_Surface* tpSurf = TTF_RenderText_Solid(fontGlobal, tp_text.c_str(), white);
            SDL_Texture* tpTex = SDL_CreateTextureFromSurface(renderer, tpSurf);
            SDL_Rect tpRect = { 660, (HUD_HEIGHT - tpSurf->h)/2, tpSurf->w, tpSurf->h };
            SDL_FreeSurface(tpSurf);
            SDL_RenderCopy(renderer, tpTex, NULL, &tpRect);
            SDL_DestroyTexture(tpTex);

            // Draw 7 teleport bars
            int bar_x = 700;
            int bar_y = HUD_HEIGHT/2 - 10;
            int bar_width = 10;
            int bar_height = 20;
            int bar_spacing = 2;
            for(int i=0; i<7; i++){
                SDL_Rect barRect = { bar_x + i*(bar_width + bar_spacing), bar_y, bar_width, bar_height };
                if(i < shared_teleports){
                    SDL_SetRenderDrawColor(renderer, 0, 255, 0, 255);
                } else {
                    SDL_SetRenderDrawColor(renderer, 80, 80, 80, 255);
                }
                SDL_RenderFillRect(renderer, &barRect);
            }

            if(game_state == APPLE_BREAK){
                SDL_Color red = {255,0,0,255};
                SDL_Surface* tb = TTF_RenderText_Solid(fontGlobal, "VULNERABLE MODE", red);
                SDL_Texture* tt = SDL_CreateTextureFromSurface(renderer, tb);
                int mazeHeight = ROWS * CELL_SIZE;
                SDL_Rect tr = { SCREEN_WIDTH/2 - tb->w/2, HUD_HEIGHT + mazeHeight/2 - tb->h/2, tb->w, tb->h };
                SDL_FreeSurface(tb);
                SDL_RenderCopy(renderer, tt, NULL, &tr);
                SDL_DestroyTexture(tt);
            }

            if(game_state == LEVEL_BREAK){
                SDL_Color green = {0,255,0,255};
                SDL_Surface* tb = TTF_RenderText_Solid(fontGlobal, "LEVEL UP!", green);
                SDL_Texture* tt = SDL_CreateTextureFromSurface(renderer, tb);
                int mazeHeight = ROWS * CELL_SIZE;
                SDL_Rect tr = { SCREEN_WIDTH/2 - tb->w/2, HUD_HEIGHT + mazeHeight/2 - tb->h/2, tb->w, tb->h };
                SDL_FreeSurface(tb);
                SDL_RenderCopy(renderer, tt, NULL, &tr);
                SDL_DestroyTexture(tt);
            }
        }

        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }

    // Cleanup
    for(int i=0;i<4;i++) if(playerTextures[i]) SDL_DestroyTexture(playerTextures[i]);
    for(int vi=0; vi<4; ++vi){
        for(int d=0; d<4; ++d) if(villainTextures[vi][d]) SDL_DestroyTexture(villainTextures[vi][d]);
    }
    if(appleTexture) SDL_DestroyTexture(appleTexture);
    if(appleSound) Mix_FreeChunk(appleSound);
    if(teleportSound) Mix_FreeChunk(teleportSound);
    if(gameoverSound) Mix_FreeChunk(gameoverSound);
    if(munchSound) Mix_FreeChunk(munchSound);
    if(bgMusic) Mix_FreeMusic(bgMusic);
    if(vulnMusic) Mix_FreeMusic(vulnMusic);
    if(intermissionMusic) Mix_FreeMusic(intermissionMusic);
    if(introMusic) Mix_FreeMusic(introMusic);
    Mix_CloseAudio();
    if(fontGlobal) TTF_CloseFont(fontGlobal);
    TTF_Quit();
    
    if(client_socket) SDLNet_TCP_Close(client_socket);
    if(server_socket) SDLNet_TCP_Close(server_socket);
    SDLNet_Quit();
    
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}