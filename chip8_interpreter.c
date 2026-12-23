#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <time.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_audio.h>
#include <SDL3_image/SDL_image.h>

#define WINDOW_TITLE "Chip8 Emulator"
#define WINDOW_WIDTH 1280
#define WINDOW_HEIGHT 640

#define AUDIO_SAMPLE_BUFFER 2
#define AUDIO_VOLUME 3000

#define CHIP8_FONTSET_MEM_IDNEX 0
#define CHIP8_FONTSET_SIZE 80
#define CHIP8_WIDTH 64
#define CHIP8_HEIGHT 32
#define CHIP8_FREQUENCY_MS 1000/60
#define CHIP8_IPC 10
#define CHIP8_AUDIO_FREQ 880

uint8_t FONT_BYTE_SIZE = 5;

const unsigned char chip8_fontset[CHIP8_FONTSET_SIZE] = {
	0xF0, 0x90, 0x90, 0x90, 0xF0,		// 0
	0x20, 0x60, 0x20, 0x20, 0x70,		// 1
	0xF0, 0x10, 0xF0, 0x80, 0xF0,		// 2
	0xF0, 0x10, 0xF0, 0x10, 0xF0,		// 3
	0x90, 0x90, 0xF0, 0x10, 0x10,		// 4
	0xF0, 0x80, 0xF0, 0x10, 0xF0,		// 5
	0xF0, 0x80, 0xF0, 0x90, 0xF0,		// 6
	0xF0, 0x10, 0x20, 0x40, 0x40,		// 7
	0xF0, 0x90, 0xF0, 0x90, 0xF0,		// 8
	0xF0, 0x90, 0xF0, 0x10, 0xF0,		// 9
	0xF0, 0x90, 0xF0, 0x90, 0x90,		// A
	0xE0, 0x90, 0xE0, 0x90, 0xE0,		// B
	0xF0, 0x80, 0x80, 0x80, 0xF0,		// C
	0xE0, 0x90, 0x90, 0x90, 0xE0,		// D
	0xF0, 0x80, 0xF0, 0x80, 0xF0,		// E
	0xF0, 0x80, 0xF0, 0x80, 0x80		// F
};

void Usage() {
    char buff[128];
    sprintf(buff, "Chip8 Interpreter: Execute any chip8 program\nUsage: ./chip8_interpreter 'file name' 'custom fonts (optional)'\n");
    write(1, buff, strlen(buff));
    exit(1);
}

void ErrorExit(char* msg) {
    char buff[1024];
    if (errno != 0){
        perror(msg);
        snprintf(buff, sizeof(buff), "%s: %s", msg, strerror(errno));
        errno = 0;
    }
    else {
        write (2, msg, strlen(msg));
        snprintf(buff, sizeof(buff), "%s", msg);
    } 
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error", buff, NULL);
    exit(-1);
}

typedef struct sdl_struct {
    SDL_Window* window;
    SDL_Renderer* renderer;
    SDL_Texture* texture;
    SDL_AudioStream* audio;
    SDL_AudioSpec audio_spec;
    int beep_sample_count;
    int audio_volume;
    int audio_frequency;
    int audio_period;
    uint16_t samples_played;
    SDL_TimerID timer;
    SDL_Event event;
} sdl_t;

void freeSDL(sdl_t* instance) {
    if (instance->timer != 0) SDL_RemoveTimer(instance->timer);
    if (instance->texture != NULL) SDL_DestroyTexture(instance->texture);
    if (instance->renderer != NULL) SDL_DestroyRenderer(instance->renderer);
    if (instance->window != NULL) SDL_DestroyWindow(instance->window);
    if (instance->audio != NULL) SDL_DestroyAudioStream(instance->audio);
    SDL_Quit();
}

void initSDL(sdl_t* instance) {
    SDL_SetAppMetadata("Mouse8", "1.0", "com.local.mouse8");
    if (!SDL_Init(SDL_INIT_AUDIO | SDL_INIT_VIDEO)) {char buff[256]; sprintf(buff, "Failed to initialize SDL: %s\n", SDL_GetError()); ErrorExit(buff);}
    SDL_SetHint("SDL_VIDEO_X11_WMCLASS", "mouse8");
    instance->window = SDL_CreateWindow(WINDOW_TITLE, WINDOW_WIDTH, WINDOW_HEIGHT, SDL_WINDOW_RESIZABLE);
    if (instance->window == NULL) {char buff[256]; sprintf(buff, "Failed to create SDL window: %s\n", SDL_GetError()); ErrorExit(buff);}
    instance->renderer = SDL_CreateRenderer(instance->window, NULL);
    if (instance->renderer == NULL) {char buff[256]; sprintf(buff, "Failed to create SDL renderer: %s\n", SDL_GetError()); ErrorExit(buff);}
    if (!(SDL_SetRenderLogicalPresentation(instance->renderer, 64, 32, SDL_LOGICAL_PRESENTATION_LETTERBOX)))  {char buff[256]; sprintf(buff, "Failed to set SDL renderer internal resolution: %s\n", SDL_GetError()); ErrorExit(buff);}
    SDL_Surface* icon = IMG_Load("img/icon.png");
    if (icon != NULL)       {SDL_SetWindowIcon(instance->window, icon); SDL_DestroySurface(icon);}
    instance->texture = SDL_CreateTexture(instance->renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, CHIP8_WIDTH, CHIP8_HEIGHT);
    if (instance->texture == NULL)   {char buff[256]; sprintf(buff, "Failed to create SDL render texture: %s\n", SDL_GetError()); ErrorExit(buff);}
    SDL_SetTextureScaleMode(instance->texture, SDL_SCALEMODE_NEAREST);

    instance->audio_spec.format = SDL_AUDIO_S16;
    instance->audio_spec.channels = 1;
    instance->audio_spec.freq = 44100;
    instance->audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &instance->audio_spec, NULL, NULL);
    if (instance->audio == NULL)        {char buff[256]; sprintf(buff, "Failed to initialize SDL audio stream: %s\n", SDL_GetError()); ErrorExit(buff);}
    instance->beep_sample_count = instance->audio_spec.freq / 60;
    
    instance->audio_volume = AUDIO_VOLUME;
    instance->audio_frequency = CHIP8_AUDIO_FREQ;
    instance->audio_period = instance->audio_spec.freq / instance->audio_frequency;
    instance->samples_played = 0;

    SDL_ResumeAudioStreamDevice(instance->audio);
}

void instinitSDL(sdl_t* instance) {
    SDL_SetRenderDrawColor(instance->renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
    SDL_RenderPresent(instance->renderer);
}

void sdl_play_audio(sdl_t* instance) {
    int target_buffer_samples = instance->beep_sample_count * AUDIO_SAMPLE_BUFFER; 

    int current_bytes_queued = SDL_GetAudioStreamQueued(instance->audio);
    int current_samples_queued = current_bytes_queued / sizeof(int16_t);

    int samples_to_generate = target_buffer_samples - current_samples_queued;
    if (samples_to_generate <= 0) return;
    if (samples_to_generate > 4096) samples_to_generate = 4096;

    int16_t temp_buffer[4096]; 

    for (int i = 0; i < samples_to_generate; ++i) {
        uint64_t current_time = instance->samples_played + i;
        if ((current_time % instance->audio_period) < (uint64_t)(instance->audio_period / 2)) {
            temp_buffer[i] = instance->audio_volume;
        } else {
            temp_buffer[i] = -instance->audio_volume;
        }
    }

    // 6. Push the data and update the clock
    SDL_PutAudioStreamData(instance->audio, temp_buffer, samples_to_generate * sizeof(int16_t));
    instance->samples_played += samples_to_generate;
    instance->samples_played %= instance->audio_period;
}

typedef struct chip8 {
    bool sleeping;
    uint8_t mem[4096];
    uint16_t PC;
    uint8_t SP;
    uint16_t stack[16];
    uint8_t V[16];
    uint16_t I;
    uint8_t DT, ST;
    uint8_t display[CHIP8_WIDTH*CHIP8_HEIGHT];
    uint8_t keyboard_codes[16];
    uint16_t pressed_keys;
    uint16_t prev_keys;
} chip8_t;

/*** @brief Initializes the cpu and loads the fonts and given program to memory*/
void chip8_initialize(chip8_t* cpu, int file, char* fonts_file) {
    cpu->sleeping = false;
    for (size_t i = 0; i < sizeof(cpu->display); ++i) {cpu->display[i] = 0;}
    ssize_t file_size = lseek(file, 0, SEEK_END);
        if (file_size > (4096 - 512)) ErrorExit("Error: Program too large\n");
        if (file_size == -1) ErrorExit("Error: Failed to get program size\n");
    lseek(file, 0, SEEK_SET);
    read(file, &cpu->mem[0x200], file_size*sizeof(uint8_t));
    close(file);
    for (int i = 0; i < 0x200; ++i) {cpu->mem[i] = 0;}
    for (int i = 0; i < 16; ++i) {
        cpu->V[i] = 0;
        cpu->stack[i] = 0;
    }
    cpu->PC = 0x200;
    cpu->SP = 0;
    cpu->I = 0;
    cpu->DT = 0;
    cpu->ST = 0;

    // font loading
    if (fonts_file == NULL) {
        for (int i = 0; i < CHIP8_FONTSET_SIZE; ++i) {
            cpu->mem[i+CHIP8_FONTSET_MEM_IDNEX] = chip8_fontset[i];
        }
    } else {
        int fonts = open(fonts_file, O_RDONLY);
        if (fonts == -1) {
            char buff[256];
            sprintf(buff, "Fonts file not found\n%s", "'chip8_fonts.bin'");
            ErrorExit(buff);
        }
        uint8_t buff[1024];
        int bytes_read = read(fonts, buff, sizeof(buff)-1);
        if (read(fonts, buff, sizeof(buff)) > 0) ErrorExit("Error: The fonts format is not correct (file is too large)\n");
        buff[bytes_read] = '\0';
        uint16_t mem_index = CHIP8_FONTSET_MEM_IDNEX;  
        char* sprite = strtok((char *)buff, " \n\t");
        while (sprite != NULL) {
            if (strlen(sprite) != 8 || mem_index >= CHIP8_FONTSET_SIZE + CHIP8_FONTSET_MEM_IDNEX) ErrorExit("Error: The fonts format is not correct\n");
            cpu->mem[mem_index] = (uint8_t)strtol(sprite, NULL, 2);;
            ++mem_index;
            sprite = strtok(NULL, " \n\t");
        }
        if (mem_index < CHIP8_FONTSET_SIZE) ErrorExit("Error: The fonts format is not correct (too few characters)\n");
        close(fonts);
    }
    cpu->pressed_keys = 0;
    cpu->prev_keys = 0;
    // sdl keyboard mapping
    cpu->keyboard_codes[0x0] = SDL_SCANCODE_X;
    cpu->keyboard_codes[0x1] = SDL_SCANCODE_1;
    cpu->keyboard_codes[0x2] = SDL_SCANCODE_2;
    cpu->keyboard_codes[0x3] = SDL_SCANCODE_3;
    cpu->keyboard_codes[0x4] = SDL_SCANCODE_Q;
    cpu->keyboard_codes[0x5] = SDL_SCANCODE_W;
    cpu->keyboard_codes[0x6] = SDL_SCANCODE_E;
    cpu->keyboard_codes[0x7] = SDL_SCANCODE_A;
    cpu->keyboard_codes[0x8] = SDL_SCANCODE_S;
    cpu->keyboard_codes[0x9] = SDL_SCANCODE_D;
    cpu->keyboard_codes[0xA] = SDL_SCANCODE_Z;
    cpu->keyboard_codes[0xB] = SDL_SCANCODE_C;
    cpu->keyboard_codes[0xC] = SDL_SCANCODE_4;
    cpu->keyboard_codes[0xD] = SDL_SCANCODE_R;
    cpu->keyboard_codes[0xE] = SDL_SCANCODE_F;
    cpu->keyboard_codes[0xF] = SDL_SCANCODE_V;
}

/*** @brief Executes a whole cpu cycle, returns true when executing a wait for v-blank instruction*/
bool chip8_cycle(chip8_t* cpu) {
    if (cpu->PC >= 4095) ErrorExit("Program Error: Try to access out of bounds memory\n");
    uint16_t opcode = (cpu->mem[cpu->PC] << 8 | cpu->mem[cpu->PC + 1]);
    cpu->PC += 2; 
    uint8_t opcode_nibble = opcode >> 12 & 0x000F;
    uint16_t NNN = opcode & 0x0FFF;
    uint8_t KK = opcode & 0x00FF;
    uint8_t N = opcode & 0x000F;
    uint8_t X = (opcode & 0x0F00) >> 8;
    uint8_t Y = (opcode & 0x00F0) >> 4;
    
    switch (opcode_nibble)
    {
    case 0x0:
        switch (opcode)
        {
        case 0x00E0:    // CLS
            for (size_t i = 0; i < sizeof(cpu->display); ++i) {
                cpu->display[i] = 0;
            }
            break;
        case 0x00EE:     // RET
            if (cpu->SP == 0)   ErrorExit("Program Error: Stack underflow\n");
            --cpu->SP;
            cpu->PC = cpu->stack[cpu->SP];
            break;
        default:        // SYS addr
            // We will treat it as a NOP 
            break;
        }
        break;
    case 0x1:           // JP addr
        cpu->PC = NNN;
        break;
    case 0x2:           // CALL addr
        if (cpu->SP > 15)   ErrorExit("Program Error: Exceeded stack limit\n");
        cpu->stack[cpu->SP] = cpu->PC;
        ++cpu->SP;
        cpu->PC = NNN;
        break;
    case 0x3:           // SE Vx, byte
        if (cpu->V[X] == KK) cpu->PC += 2;
        break;
    case 0x4:           // SNE Vx, byte
        if (cpu->V[X] != KK) cpu->PC += 2;
        break;
    case 0x5:           // SE Vx, Vy
        if (cpu->V[X] == cpu->V[Y]) cpu->PC += 2;
        break;
    case 0x6:           // LD Vx, byte
        cpu->V[X] = KK;
        break;
    case 0x7:           // ADD Vx, byte
        cpu->V[X] += KK;
        break;
    case 0x8:
        switch (N)
        {
        uint8_t flag;
        case 0x0:         // Vx, Vy
            cpu->V[X] = cpu->V[Y];
            break;
        case 0x1:         // OR Vx, Vy
            cpu->V[X] |= cpu->V[Y];
            cpu->V[0xF] = 0;
            break;
        case 0x2:         // AND Vx, Vy
            cpu->V[X] &= cpu->V[Y];
            cpu->V[0xF] = 0;
            break;
        case 0x3:         // XOR Vx, Vy
            cpu->V[X] ^= cpu->V[Y];
            cpu->V[0xF] = 0;
            break;
        case 0x4:         // ADD Vx, Vy
            uint16_t sum = cpu->V[X] + cpu->V[Y];
            cpu->V[X] = sum & 0xFF;
            cpu->V[0xF] = sum & 0xFF00 ? 1 : 0;
            break;
        case 0x5:         // SUB Vx, Vy
            flag = cpu->V[X] >= cpu->V[Y] ? 1 : 0;
            cpu->V[X] -= cpu->V[Y];
            cpu->V[0xF] = flag;
            break;
        case 0x6:         // SHR Vx {, Vy}
            cpu->V[X] = cpu->V[Y];
            flag = cpu->V[X] & 0x01;
            cpu->V[X] >>= 1;
            cpu->V[0xF] = flag;
            break;
        case 0x7:         // SUBN Vx, Vy
            flag = cpu->V[Y] >= cpu->V[X] ? 1 : 0;
            cpu->V[X] = cpu->V[Y] - cpu->V[X]; 
            cpu->V[0xF] = flag;
            break;
        case 0xE:         // SHL Vx {, Vy}
            cpu->V[X] = cpu->V[Y];
            flag = (cpu->V[X] & 0x80) ? 1 : 0;
            cpu->V[X] <<= 1;
            cpu->V[0xF] = flag;
            break;
        default:
            char buff[128];
            sprintf(buff, "Program Error: Invalid instruction at adress 0x%04X\n", cpu->PC-2);
            ErrorExit(buff);
            break;
        }
        break;
    case 0x9:           // SNE Vx, Vy
        if (cpu->V[X] != cpu->V[Y]) cpu->PC += 2;
        break;
    case 0xA:           // Annn - LD I, addr
        cpu->I = NNN;
        break;
    case 0xB:           // JP V0, addr
        cpu->PC = cpu->V[0x0] + NNN;    if (cpu->PC >= 4095) ErrorExit("Program Error: Try to access out of bounds memory\n");
        break;
    case 0xC:           // RND Vx, byte
        cpu->V[X] = rand()%256 & 0x0000000000FF & KK;
        break;
    case 0xD:           // DRW Vx, Vy, nibble
        uint8_t x_start = cpu->V[X] % CHIP8_WIDTH;
        uint8_t y_start = cpu->V[Y] % CHIP8_HEIGHT;
        uint8_t flag = 0;
        for (int col = 0; col < N; ++col) {
            if (y_start + col >= CHIP8_HEIGHT) break;
            if (cpu->I + col >= 4096) ErrorExit("Program Error: Sprite out of bounds memory\n");
            uint8_t sprite_byte = cpu->mem[cpu->I+col];
            for (int row = 0; row < 8; ++row) {
                if (x_start + row >= CHIP8_WIDTH) continue;
                uint16_t index = x_start+row + (y_start+col)*CHIP8_WIDTH;
                if (cpu->display[index] & sprite_byte & 0x80) flag = 1;
                cpu->display[index] ^= (sprite_byte & 0x80);
                sprite_byte <<= 1;
            }
        }
        cpu->V[0xF] = flag;
        //return true;
        break;
    case 0xE:
        switch (KK)
        {
        case 0x9E:      // SKP Vx
            if (cpu->V[X] > 0xF)    ErrorExit("Program Error: Try to access invalid key\n");
            if (cpu->pressed_keys & (0x0001 << cpu->V[X])) cpu->PC += 2;
            break;
        case 0xA1:      // SKNP Vx
            if (cpu->V[X] > 0xF)    ErrorExit("Program Error: Try to access invalid key\n");
            if (!(cpu->pressed_keys & (0x0001 << cpu->V[X]))) cpu->PC += 2;
            break;
        default:
            char buff[128];
            sprintf(buff, "Program Error: Invalid instruction at adress 0x%04X\n", cpu->PC-2);
            ErrorExit(buff);
            break;
        }
        break;
    case 0xF:
        switch (KK)
        {
        case 0x07:      // LD Vx, DT
            cpu->V[X] = cpu->DT;
            break;
        case 0x0A:      // LD Vx, K
            cpu->sleeping = true;
            cpu->PC -= 2;
            for (int i = 0; i < 16; ++i) {
                if (cpu->pressed_keys & (0x0001 << i));
                else if (cpu->prev_keys & (0x0001 << i)) {
                    cpu->sleeping = false;
                    cpu->V[X] = i;
                    cpu->PC += 2;
                    break;
                }
            }
            if (cpu->sleeping) return true;
            break;
        case 0x15:      // LD DT, Vx
            cpu->DT = cpu->V[X];
            break;
        case 0x18:      // LD ST, Vx
            cpu->ST = cpu->V[X];
            break;
        case 0x1E:      // ADD I, Vx
            cpu->I += cpu->V[X];
            break;
        case 0x29:      // LD F, Vx
            cpu->I = FONT_BYTE_SIZE * (cpu->V[X] & 0x0F) + CHIP8_FONTSET_MEM_IDNEX;
            break;
        case 0x33:
            if (cpu->I + 2 >= 4096) ErrorExit("Program Error: Try to access out of bounds memory\n");
            cpu->mem[cpu->I] = (cpu->V[X] / 100) % 10;
            cpu->mem[cpu->I+1] = (cpu->V[X] / 10) % 10;
            cpu->mem[cpu->I+2] = cpu->V[X] % 10;
            break;
        case 0x55:
            for (uint8_t i = 0; i <= X; ++i) {
                if (cpu->I > 4095) ErrorExit("Program Error: Try to access out of bounds memory\n");
                cpu->mem[cpu->I] = cpu->V[i];
                ++cpu->I;
            }
            break;
        case 0x65:
            for (uint8_t i = 0; i <= X; ++i) {
                if (cpu->I > 4095) ErrorExit("Program Error: Try to access out of bounds memory\n");
                cpu->V[i] = cpu->mem[cpu->I];
                ++cpu->I;
            }
            break;
        default:
            char buff[128];
            sprintf(buff, "Program Error: Invalid instruction at adress 0x%04X\n", cpu->PC-2);
            ErrorExit(buff);
            break;
        }
        break;
    default:
        char buff[128];
        sprintf(buff, "Program Error: Invalid instruction at adress 0x%04X\n", cpu->PC-2);
        ErrorExit(buff);
        break;
    }

    printf("PC: 0x%04X | Opcode: 0x%04X | V0: %02X | V1: %02X | I: %04X\n", 
       cpu->PC - 2, opcode, cpu->V[0], cpu->V[1], cpu->I);

    return false;
}

void chip8_update_keyboard (chip8_t* cpu) {
    const bool* key_state = SDL_GetKeyboardState(NULL);
    cpu->prev_keys = cpu->pressed_keys;
    cpu->pressed_keys = 0;
    for (int i = 0; i < 16; ++i) {
        if (key_state[cpu->keyboard_codes[i]]) {
            cpu->pressed_keys |= (0x0001 << i);
        }
    }
}

void update_screen(chip8_t* cpu, sdl_t* instance) {
    SDL_RenderClear(instance->renderer);
    int screenpixelcount = CHIP8_WIDTH * CHIP8_HEIGHT;
    uint16_t pixels[screenpixelcount];
    for (int i = 0; i < screenpixelcount; i++) {
        pixels[i] = (cpu->display[i] ? 0xFFFF : 0x0000);
    }
    SDL_UpdateTexture(instance->texture, NULL, pixels, 64 * sizeof(uint16_t));
    SDL_RenderTexture(instance->renderer, instance->texture, NULL, NULL);
    SDL_RenderPresent(instance->renderer);
}

Uint32 enable_cycle_flag(void* input, SDL_TimerID timerID, Uint32 interval) {
    (void)timerID;
    atomic_bool* flag = (atomic_bool *)input;
    atomic_store(flag, true);
    return interval;
}

int main(int argc, char* argv[]) {
    bool custom_fonts = true;
    if (argc > 3 || argc < 2) {
        Usage();
    } else
    if (argc == 2) {
        custom_fonts = false;
    }

    srand(time(NULL));

    int file = open(argv[1], O_RDONLY);     if (file == -1) ErrorExit(argv[1]);
    chip8_t cpu;
    if (custom_fonts) chip8_initialize(&cpu, file, argv[2]);
    else chip8_initialize(&cpu, file, NULL);
    
    sdl_t sdl_instance;
    initSDL(&sdl_instance);
    instinitSDL(&sdl_instance);

    atomic_bool cycle_flag = false;
    sdl_instance.timer = SDL_AddTimer(CHIP8_FREQUENCY_MS, enable_cycle_flag, &cycle_flag);
    while (1) {
        while(SDL_PollEvent(&sdl_instance.event)) {
            if (sdl_instance.event.type == SDL_EVENT_QUIT) {
                freeSDL(&sdl_instance);
                return 0;
            }
        }
        if (atomic_exchange(&cycle_flag, false)) {
            if (cpu.DT > 0) --cpu.DT;
            if (cpu.ST > 0) {
                --cpu.ST;
                sdl_play_audio(&sdl_instance);
            }
            chip8_update_keyboard(&cpu);
            for (int i = 0; i < CHIP8_IPC; ++i) {
                if (chip8_cycle(&cpu)) break;
            }
            update_screen(&cpu, &sdl_instance);
        }
        SDL_Delay(1);
    }
}