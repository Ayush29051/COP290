// pacman_client.cpp
// 2-Player Pacman Client - connects to server and renders game state
// Compile: g++ -std=c++17 pacman_client.cpp -lSDL2 -lSDL2_ttf -lSDL2_mixer -lSDL2_net -o pacman_client

#include "network_protocol.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_mixer.h>
#include <SDL2/SDL_net.h>
#include <iostream>
#include <string>
#include <cstring>
#include <vector>

using namespace std;

const int PADDING = 4;
const float INTRO_DURATION = 4.0f;

TCPsocket client_socket = nullptr;
bool connected = false;
NetworkGameState net_state = NET_WAITING_FOR_CLIENT;
Uint32 intro_start_ticks = 0;

SDL_Texture* playerTextures[4] = {nullptr};
SDL_Texture* villainTextures[4][4];
SDL_Texture* appleTexture = nullptr;
TTF_Font* fontGlobal = nullptr;

Mix_Music* bgMusic = nullptr;
Mix_Music* vulnMusic = nullptr;
Mix_Music* intermissionMusic = nullptr;
Mix_Music* introMusic = nullptr;
Mix_Chunk* appleSound = nullptr;
Mix_Chunk* teleportSound = nullptr;
Mix_Chunk* gameoverSound = nullptr;
Mix_Chunk* munchSound = nullptr;

SDL_Texture* makeRenderTargetCopy(SDL_Renderer* renderer, SDL_Texture* src, double angle, SDL_RendererFlip flip, int size){
    SDL_Texture* target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, size, size);
    if(!target) return nullptr;
    SDL_SetTextureBlendMode(target, SDL_BLENDMODE_BLEND);
    SDL_SetRenderTarget(renderer, target);
    SDL_SetRenderDrawColor(renderer,0,0,0,0);
    SDL_RenderClear(renderer);
    SDL_Rect dst = {0,0,size,size};
    SDL_RenderCopyEx(renderer, src, nullptr, &dst, angle, nullptr, flip);
    SDL_SetRenderTarget(renderer, nullptr);
    return target;
}

bool connectToServer(const char* host){
    if(SDLNet_Init() < 0){
        cerr << "SDLNet_Init failed: " << SDLNet_GetError() << "\n";
        return false;
    }
    
    IPaddress ip;
    if(SDLNet_ResolveHost(&ip, host, DEFAULT_PORT) < 0){
        cerr << "SDLNet_ResolveHost failed: " << SDLNet_GetError() << "\n";
        return false;
    }
    
    client_socket = SDLNet_TCP_Open(&ip);
    if(!client_socket){
        cerr << "SDLNet_TCP_Open failed: " << SDLNet_GetError() << "\n";
        return false;
    }
    
    ClientHelloPacket hello;
    SDLNet_TCP_Send(client_socket, &hello, sizeof(hello));
    
    ServerWelcomePacket welcome;
    int received = SDLNet_TCP_Recv(client_socket, &welcome, sizeof(welcome));
    if(received <= 0 || !welcome.accepted){
        cerr << "Server rejected connection\n";
        SDLNet_TCP_Close(client_socket);
        return false;
    }
    
    // Wait for start game signal
    StartGamePacket start;
    received = SDLNet_TCP_Recv(client_socket, &start, sizeof(start));
    if(received <= 0){
        cerr << "Failed to receive start signal\n";
        SDLNet_TCP_Close(client_socket);
        return false;
    }
    
    cout << "Connected to server!\n";
    cout << "Starting intro...\n";
    connected = true;
    net_state = NET_PLAYING_INTRO;
    intro_start_ticks = SDL_GetTicks();
    
    return true;
}

void sendInput(int queued_direction, bool teleport_requested, int teleport_x, int teleport_y){
    if(!connected) return;
    
    ClientInputPacket input;
    input.queued_direction = queued_direction;
    input.teleport_requested = teleport_requested;
    input.teleport_x = teleport_x;
    input.teleport_y = teleport_y;
    
    int sent = SDLNet_TCP_Send(client_socket, &input, sizeof(input));
    if(sent < (int)sizeof(input)){
        cerr << "Failed to send input - disconnecting\n";
        connected = false;
        net_state = NET_DISCONNECTED;
    }
}

bool receiveGameState(GameStatePacket &state){
    if(!connected) return false;

    memset(&state, 0, sizeof(state));
    uint8_t* ptr = reinterpret_cast<uint8_t*>(&state);
    int total_received = 0;
    int expected = sizeof(state);

    while(total_received < expected){
        int received = SDLNet_TCP_Recv(client_socket, ptr + total_received, expected - total_received);
        if(received <= 0){
            cerr << "Connection lost\n";
            connected = false;
            net_state = NET_DISCONNECTED;
            return false;
        }
        total_received += received;
    }

    if(state.msg_type == MSG_DISCONNECT){
        cerr << "Server sent disconnect\n";
        connected = false;
        net_state = NET_DISCONNECTED;
        return false;
    }

    if(state.msg_type != MSG_GAME_STATE){
        cerr << "Unexpected message type: " << (int)state.msg_type << "\n";
        return false;
    }

    return true;
}

void drawMaze(SDL_Renderer* renderer, const GameStatePacket &state){
    SDL_SetRenderDrawColor(renderer,0,0,255,255);
    for(int y=0; y<state.rows; y++){
        for(int x=0; x<state.cols; x++){
            int baseX = x * state.cell_size;
            int baseY = state.hud_height + y * state.cell_size;
            
            int idx = y * state.cols + x;
            if(idx >= 400) continue;
            
            uint8_t walls = state.maze_walls[idx];
            if(walls & (1 << 0))
                SDL_RenderDrawLine(renderer, baseX, baseY, baseX + state.cell_size, baseY);
            if(walls & (1 << 1))
                SDL_RenderDrawLine(renderer, baseX + state.cell_size, baseY, baseX + state.cell_size, baseY + state.cell_size);
            if(walls & (1 << 2))
                SDL_RenderDrawLine(renderer, baseX, baseY + state.cell_size, baseX + state.cell_size, baseY + state.cell_size);
            if(walls & (1 << 3))
                SDL_RenderDrawLine(renderer, baseX, baseY, baseX, baseY + state.cell_size);
        }
    }
}

int main(int argc, char* argv[]){
    if(argc < 2){
        cout << "Usage: " << argv[0] << " <server_ip>\n";
        cout << "Example: " << argv[0] << " 192.168.1.100\n";
        cout << "Or use 'localhost' for same machine testing\n";
        return -1;
    }
    
    const char* server_host = argv[1];
    
    if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0){
        cerr << "SDL_Init failure: " << SDL_GetError() << "\n";
        return -1;
    }
    if(TTF_Init() != 0){ cerr << "TTF_Init failed\n"; return -1; }
    if(Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0){ cerr << "Mix_OpenAudio failed\n"; }
    
    if(!connectToServer(server_host)){
        cerr << "Failed to connect to server\n";
        return -1;
    }
    
    // Wait for first game state
    GameStatePacket initial_state;
    if(!receiveGameState(initial_state)){
        cerr << "Failed to receive initial state\n";
        return -1;
    }
    
    SDL_Window* window = SDL_CreateWindow("2D Pacman Client - P2", 
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 
        initial_state.screen_width, initial_state.screen_height, 
        SDL_WINDOW_SHOWN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if(!renderer){ cerr<<"Renderer failed\n"; return -1; }
    
    fontGlobal = TTF_OpenFont("/System/Library/Fonts/Supplemental/Arial.ttf", 24);
    if(!fontGlobal) fontGlobal = TTF_OpenFont("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 24);
    if(!fontGlobal){ cerr<<"Failed to load any font\n"; return -1; }
    
    // Load audio
    bgMusic = Mix_LoadMUS("sounds/bgmusic.wav");
    vulnMusic = Mix_LoadMUS("sounds/vuln.wav");
    intermissionMusic = Mix_LoadMUS("sounds/intermission.wav");
    introMusic = Mix_LoadMUS("sounds/intro.wav");
    appleSound = Mix_LoadWAV("sounds/apple.wav");
    teleportSound = Mix_LoadWAV("sounds/teleport.wav");
    gameoverSound = Mix_LoadWAV("sounds/gameover.wav");
    munchSound = Mix_LoadWAV("sounds/munch_a.wav");
    
    // Load textures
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
    playerTextures[3] = makeRenderTargetCopy(renderer, playerOrig, 0.0, SDL_FLIP_HORIZONTAL, initial_state.cell_size);
    playerTextures[0] = makeRenderTargetCopy(renderer, playerOrig, -90.0, SDL_FLIP_NONE, initial_state.cell_size);
    playerTextures[2] = makeRenderTargetCopy(renderer, playerOrig, 90.0, SDL_FLIP_NONE, initial_state.cell_size);
    
    for(int vi=0; vi<4; vi++){
        villainTextures[vi][1] = villainOrigs[vi];
        villainTextures[vi][3] = makeRenderTargetCopy(renderer, villainOrigs[vi], 0.0, SDL_FLIP_HORIZONTAL, initial_state.cell_size);
        villainTextures[vi][0] = makeRenderTargetCopy(renderer, villainOrigs[vi], -90.0, SDL_FLIP_NONE, initial_state.cell_size);
        villainTextures[vi][2] = makeRenderTargetCopy(renderer, villainOrigs[vi], 90.0, SDL_FLIP_NONE, initial_state.cell_size);
    }
    
    // Start intro music
    if(introMusic) Mix_PlayMusic(introMusic, -1);
    
    bool running = true;
    int queued_direction = -1;
    bool teleport_requested = false;
    int teleport_x = -1, teleport_y = -1;
    
    GameStatePacket current_state = initial_state;
    int fail_count = 0;
    uint8_t last_game_state = 255;
    net_state=NET_PLAYING_INTRO;
    
    SDL_PumpEvents();
    while(running){
        // Check intro completion on client side
        
        if(net_state == NET_PLAYING_INTRO){
            
            Uint32 intro_elapsed = SDL_GetTicks() - intro_start_ticks;
            if(intro_elapsed >= (Uint32)(INTRO_DURATION * 1000.0f)){
                net_state = NET_PLAYING;
                if(introMusic) Mix_HaltMusic();
                if(bgMusic) Mix_PlayMusic(bgMusic, -1);
            }
            else{
                
                SDL_SetRenderDrawColor(renderer, 0,0,0,255);
                SDL_RenderClear(renderer);
                SDL_Color cyan = {0,255,255,255};
                SDL_Surface* introSurf = TTF_RenderText_Solid(fontGlobal, "GET READY!", cyan);
                SDL_Texture* introTex = SDL_CreateTextureFromSurface(renderer, introSurf);
                SDL_Rect introRect = { 
                    current_state.screen_width/2 - introSurf->w/2, 
                    current_state.screen_height/2 - introSurf->h/2, 
                    introSurf->w, introSurf->h 
                };
                SDL_FreeSurface(introSurf);
                SDL_RenderCopy(renderer, introTex, NULL, &introRect);
                SDL_DestroyTexture(introTex);  
                SDL_RenderPresent(renderer);
                SDL_Delay(16);
                continue;
            }
        }
        
        // Handle input
        SDL_Event event;
        queued_direction = -1;
        teleport_requested = false;
        
        while(SDL_PollEvent(&event)){
            if(event.type == SDL_QUIT){ 
                running = false; 
                break; 
            }
            if(event.type == SDL_KEYDOWN && net_state == NET_PLAYING && current_state.game_state == 0){
                if(event.key.keysym.sym == SDLK_UP) queued_direction = 0;
                if(event.key.keysym.sym == SDLK_RIGHT) queued_direction = 1;
                if(event.key.keysym.sym == SDLK_DOWN) queued_direction = 2;
                if(event.key.keysym.sym == SDLK_LEFT) queued_direction = 3;
            }
            if(event.type == SDL_MOUSEBUTTONDOWN && net_state == NET_PLAYING && current_state.game_state == 0){
                if(event.button.y < current_state.hud_height) continue;
                int mx = event.button.x / current_state.cell_size;
                int my = (event.button.y - current_state.hud_height) / current_state.cell_size;
                teleport_requested = true;
                teleport_x = mx;
                teleport_y = my;
            }
        }
        
        // Send input to server
        sendInput(queued_direction, teleport_requested, teleport_x, teleport_y);
        
        // Receive game state
        receiveGameState(current_state);
            
        if(net_state == NET_DISCONNECTED){
            if(gameoverSound) Mix_PlayChannel(-1, gameoverSound, 0);
        }

        if(net_state == NET_DISCONNECTED){
            // Show disconnected screen
            SDL_Color red = {255,0,0,255};
            SDL_Surface* dcSurf = TTF_RenderText_Solid(fontGlobal, "GAME OVER", red);
            SDL_Texture* dcTex = SDL_CreateTextureFromSurface(renderer, dcSurf);
            SDL_Rect dcRect = { 
                current_state.screen_width/2 - dcSurf->w/2, 
                current_state.screen_height/2 - dcSurf->h/2, 
                dcSurf->w, dcSurf->h 
            };
            SDL_FreeSurface(dcSurf);
            SDL_RenderCopy(renderer, dcTex, NULL, &dcRect);
            SDL_DestroyTexture(dcTex);
            SDL_RenderPresent(renderer);
            SDL_Delay(2000);
            break;
        } 
        
        // Sync network state from server
        net_state = (NetworkGameState)current_state.net_game_state;
        
        // Handle music transitions based on game state changes
        if(current_state.game_state != last_game_state){
            if(current_state.game_state == 1){ // APPLE_BREAK
                if(vulnMusic){
                    Mix_HaltMusic();
                    Mix_PlayMusic(vulnMusic, -1);
                }
            } else if(current_state.game_state == 2){ // LEVEL_BREAK
                if(intermissionMusic){
                    Mix_HaltMusic();
                    Mix_PlayMusic(intermissionMusic, -1);
                }
            } else if(current_state.game_state == 0 && last_game_state != 0){ // Back to PLAYING
                if(bgMusic){
                    Mix_HaltMusic();
                    Mix_PlayMusic(bgMusic, -1);
                }
            }
            last_game_state = current_state.game_state;
        }
        
        
        
        // ================= RENDER =================
        SDL_SetRenderDrawColor(renderer, 0,0,0,255);
        SDL_RenderClear(renderer);
        
        
            
        
        // Normal game rendering
        drawMaze(renderer, current_state);
        
        // Draw dots
        SDL_SetRenderDrawColor(renderer, 255,255,0,255);
        for(int i=0; i<current_state.num_dots; i++){
            int x = current_state.dots[i].x;
            int y = current_state.dots[i].y;
            SDL_Rect r = { 
                x * current_state.cell_size + current_state.cell_size/2 - 4, 
                current_state.hud_height + y * current_state.cell_size + current_state.cell_size/2 - 4, 
                8, 8 
            };
            SDL_RenderFillRect(renderer, &r);
        }
        
        // Draw apple
        if(current_state.apple_active){
            SDL_Rect arect = { 
                current_state.apple_x * current_state.cell_size + PADDING, 
                current_state.apple_y * current_state.cell_size + PADDING + current_state.hud_height, 
                current_state.cell_size - 2*PADDING, 
                current_state.cell_size - 2*PADDING 
            };
            SDL_RenderCopy(renderer, appleTexture, NULL, &arect);
        }
        
        // Draw Player 1 (green tint)
        int p1dir = (current_state.p1_direction >= 0) ? current_state.p1_direction : 1;
        SDL_Rect p1rect = { 
            (int)current_state.p1_px + PADDING, 
            (int)current_state.p1_py + PADDING + current_state.hud_height, 
            current_state.cell_size - 2*PADDING, 
            current_state.cell_size - 2*PADDING 
        };
        SDL_SetTextureColorMod(playerTextures[p1dir], 100, 255, 100);
        SDL_RenderCopy(renderer, playerTextures[p1dir], NULL, &p1rect);
        SDL_SetTextureColorMod(playerTextures[p1dir], 255, 255, 255);
        
        // Draw Player 2 (golden tint)
        int p2dir = (current_state.p2_direction >= 0) ? current_state.p2_direction : 1;
        SDL_Rect p2rect = { 
            (int)current_state.p2_px + PADDING, 
            (int)current_state.p2_py + PADDING + current_state.hud_height, 
            current_state.cell_size - 2*PADDING, 
            current_state.cell_size - 2*PADDING 
        };
        SDL_SetTextureColorMod(playerTextures[p2dir], 255, 220, 50);
        SDL_RenderCopy(renderer, playerTextures[p2dir], NULL, &p2rect);
        SDL_SetTextureColorMod(playerTextures[p2dir], 255, 255, 255);
        
        // Draw villains
        for(int vi=0; vi<4; vi++){
            int vdir = (current_state.villains[vi].direction >= 0) ? current_state.villains[vi].direction : 1;
            SDL_Texture* vtex = villainTextures[vi][vdir];
            SDL_Rect vrect = { 
                (int)current_state.villains[vi].px + PADDING, 
                (int)current_state.villains[vi].py + PADDING + current_state.hud_height, 
                current_state.cell_size - 2*PADDING, 
                current_state.cell_size - 2*PADDING 
            };
            SDL_RenderCopy(renderer, vtex, NULL, &vrect);
        }
        
        // Draw HUD
        SDL_Rect hudBg = {0, 0, current_state.screen_width, current_state.hud_height};
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 200);
        SDL_RenderFillRect(renderer, &hudBg);
        
        SDL_Color white = {255,255,255,255};
        
        string score_text = "Total: " + to_string(current_state.total_score) + 
                            " (P1:" + to_string(current_state.p1_score) + 
                            " P2:" + to_string(current_state.p2_score) + ")";
        SDL_Surface* scoreSurf = TTF_RenderText_Solid(fontGlobal, score_text.c_str(), white);
        SDL_Texture* scoreTex = SDL_CreateTextureFromSurface(renderer, scoreSurf);
        SDL_Rect scoreRect = {10, (current_state.hud_height - scoreSurf->h)/2, scoreSurf->w, scoreSurf->h};
        SDL_FreeSurface(scoreSurf);
        SDL_RenderCopy(renderer, scoreTex, NULL, &scoreRect);
        SDL_DestroyTexture(scoreTex);
        
        string level_text = "Lv:" + to_string(current_state.level);
        SDL_Surface* levelSurf = TTF_RenderText_Solid(fontGlobal, level_text.c_str(), white);
        SDL_Texture* levelTex = SDL_CreateTextureFromSurface(renderer, levelSurf);
        SDL_Rect levelRect = { 450, (current_state.hud_height - levelSurf->h)/2, levelSurf->w, levelSurf->h };
        SDL_FreeSurface(levelSurf);
        SDL_RenderCopy(renderer, levelTex, NULL, &levelRect);
        SDL_DestroyTexture(levelTex);
        
        string gems_text = "Gems:" + to_string(current_state.apples_collected) + "/5";
        SDL_Surface* gemsSurf = TTF_RenderText_Solid(fontGlobal, gems_text.c_str(), white);
        SDL_Texture* gemsTex = SDL_CreateTextureFromSurface(renderer, gemsSurf);
        SDL_Rect gemsRect = { 520, (current_state.hud_height - gemsSurf->h)/2, gemsSurf->w, gemsSurf->h };
        SDL_FreeSurface(gemsSurf);
        SDL_RenderCopy(renderer, gemsTex, NULL, &gemsRect);
        SDL_DestroyTexture(gemsTex);
        
        // Teleport indicator with bars
        string tp_text = "TP:";
        SDL_Surface* tpSurf = TTF_RenderText_Solid(fontGlobal, tp_text.c_str(), white);
        SDL_Texture* tpTex = SDL_CreateTextureFromSurface(renderer, tpSurf);
        SDL_Rect tpRect = { 660, (current_state.hud_height - tpSurf->h)/2, tpSurf->w, tpSurf->h };
        SDL_FreeSurface(tpSurf);
        SDL_RenderCopy(renderer, tpTex, NULL, &tpRect);
        SDL_DestroyTexture(tpTex);
        
        // Draw 7 teleport bars
        int bar_x = 700;
        int bar_y = current_state.hud_height/2 - 10;
        int bar_width = 10;
        int bar_height = 20;
        int bar_spacing = 2;
        for(int i=0; i<7; i++){
            SDL_Rect barRect = { bar_x + i*(bar_width + bar_spacing), bar_y, bar_width, bar_height };
            if(i < current_state.shared_teleports){
                SDL_SetRenderDrawColor(renderer, 0, 255, 0, 255);
            } else {
                SDL_SetRenderDrawColor(renderer, 80, 80, 80, 255);
            }
            SDL_RenderFillRect(renderer, &barRect);
        }
        
        // State overlays
        if(current_state.game_state == 1){ // APPLE_BREAK
            SDL_Color red = {255,0,0,255};
            SDL_Surface* tb = TTF_RenderText_Solid(fontGlobal, "VULNERABLE MODE", red);
            SDL_Texture* tt = SDL_CreateTextureFromSurface(renderer, tb);
            int mazeHeight = current_state.rows * current_state.cell_size;
            SDL_Rect tr = { 
                current_state.screen_width/2 - tb->w/2, 
                current_state.hud_height + mazeHeight/2 - tb->h/2, 
                tb->w, tb->h 
            };
            SDL_FreeSurface(tb);
            SDL_RenderCopy(renderer, tt, NULL, &tr);
            SDL_DestroyTexture(tt);
        }
        
        if(current_state.game_state == 2){ // LEVEL_BREAK
            SDL_Color green = {0,255,0,255};
            SDL_Surface* tb = TTF_RenderText_Solid(fontGlobal, "LEVEL UP!", green);
            SDL_Texture* tt = SDL_CreateTextureFromSurface(renderer, tb);
            int mazeHeight = current_state.rows * current_state.cell_size;
            SDL_Rect tr = { 
                current_state.screen_width/2 - tb->w/2, 
                current_state.hud_height + mazeHeight/2 - tb->h/2, 
                tb->w, tb->h 
            };
            SDL_FreeSurface(tb);
            SDL_RenderCopy(renderer, tt, NULL, &tr);
            SDL_DestroyTexture(tt);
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
    
    if(bgMusic) Mix_FreeMusic(bgMusic);
    if(vulnMusic) Mix_FreeMusic(vulnMusic);
    if(intermissionMusic) Mix_FreeMusic(intermissionMusic);
    if(introMusic) Mix_FreeMusic(introMusic);
    if(appleSound) Mix_FreeChunk(appleSound);
    if(teleportSound) Mix_FreeChunk(teleportSound);
    if(gameoverSound) Mix_FreeChunk(gameoverSound);
    if(munchSound) Mix_FreeChunk(munchSound);
    Mix_CloseAudio();
    
    if(fontGlobal) TTF_CloseFont(fontGlobal);
    TTF_Quit();
    
    if(client_socket) SDLNet_TCP_Close(client_socket);
    SDLNet_Quit();
    
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    
    return 0;
}