#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>

uint8_t FONT_BYTE_SIZE = 5;

void Usage() {
    char buff[128];
    sprintf(buff, "Chip8 Interpreter: Execute any chip8 program\nUsage: ./chip8_interpreter 'file name' 'custom fonts file (optional)'\n");
    write(1, buff, strlen(buff));
    exit(1);
}

void ErrorExit(char* msg) {
    if (errno != 0) perror(msg);
    else write (2, msg, strlen(msg));
    exit(-1);
}

typedef struct chip8 {
    uint8_t mem[4096];
    uint16_t PC;
    uint16_t SP;
    uint8_t stack[16];
    uint8_t V[16];
    uint16_t I;
    uint8_t DT, ST;
} chip8_t;

/*** @brief Initializes the cpu and loads the fonts and given program to memory*/
void chip8_initialize(chip8_t* cpu, int file, char* fonts_file) {
    ssize_t file_size = lseek(file, 0, SEEK_END);      if (file_size > (4096 - 512)) ErrorExit("Error: Program too large\n");
    lseek(file, 0, SEEK_SET);
    read(file, &cpu->mem[0x200], file_size*sizeof(uint8_t));
    cpu->PC = 0x200;
    cpu->SP = 0;
    cpu->I = 0;
    cpu->DT = 0;
    cpu->ST = 0;

    // font loading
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
    uint16_t mem_index = 0;  
    char* sprite = strtok((char *)buff, " \n\t");
    while (sprite != NULL) {
        if (strlen(sprite) != 8 || mem_index >= 80) ErrorExit("Error: The fonts format is not correct\n");
        cpu->mem[mem_index] = (uint8_t)strtol(sprite, NULL, 2);;
        ++mem_index;
        sprite = strtok(NULL, " \n\t");
    }
    if (mem_index < 80) ErrorExit("Error: The fonts format is not correct (too few characters)\n");
}

void chip8_execute(chip8_t* cpu) {
    uint16_t opcode = (cpu->mem[cpu->PC] << 8 | cpu->mem[cpu->PC + 1]);
    cpu->PC += 2;    if (cpu->PC >= 4095) ErrorExit("Program Error: Try to access out of bounds memory\n");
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
            // CLEAR DISPLAY, UNIMPLEMENTED YET
            break;
        case 0x0EE:     // RET
            cpu->PC = cpu->stack[cpu->SP];
            --cpu->SP;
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
        ++cpu->SP;
        cpu->stack[cpu->SP] = cpu->PC;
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
        case 0x0:         // Vx, Vy
            cpu->V[X] = cpu->V[Y];
            break;
        case 0x1:         // OR Vx, Vy
            cpu->V[X] |= cpu->V[Y];
            break;
        case 0x2:         // AND Vx, Vy
            cpu->V[X] &= cpu->V[Y];
            break;
        case 0x3:         // XOR Vx, Vy
            cpu->V[X] ^= cpu->V[Y];
            break;
        case 0x4:         // ADD Vx, Vy
            uint16_t sum = cpu->V[X] + cpu->V[Y];
            cpu->V[X] = sum & 0xFF;
            cpu->V[0xF] = sum & 0xFF00 ? 1 : 0;
            break;
        case 0x5:         // SUB Vx, Vy
            cpu->V[0xF] = cpu->V[X] > cpu->V[Y] ? 1 : 0;
            cpu->V[X] -= cpu->V[Y];
            break;
        case 0x6:         // SHR Vx {, Vy}
            cpu->V[0xF] = cpu->V[X] & 0x01 ? 1 : 0; 
            cpu->V[X] >>= 1;
            break;
        case 0x7:         // SUBN Vx, Vy
            cpu->V[0xF] = cpu->V[Y] > cpu->V[X] ? 1 : 0;
            cpu->V[X] = cpu->V[Y] - cpu->V[X];
            break;
        case 0xE:         // SHL Vx {, Vy}
            cpu->V[0xF] = cpu->V[X] & 0x80 ? 1 : 0; 
            cpu->V[X] <<= 1;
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
        cpu->V[X] = rand()%255 & 0x0000000000FF;
        break;
    case 0xD:           // DRW Vx, Vy, nibble
        // UNIMPLEMENTED YET
        break;
    case 0xE:
        switch (KK)
        {
        case 0x9E:      // SKP Vx
            // CHEKCS KEYBOARD, UNIMPLEMENTED YET
            break;
        case 0xA1:      // SKNP Vx
            // CHEKCS KEYBOARD, UNIMPLEMENTED YET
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
            // CHEKCS KEYBOARD, UNIMPLEMENTED YET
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
            if (cpu->V[X] & 0xF0) {
                char buff[128];
                sprintf(buff, "Program Error: Invalid instruction at adress 0x%04X\n", cpu->PC-2);
                ErrorExit(buff);
            }
            cpu->I = FONT_BYTE_SIZE * cpu->V[X];
            break;
        case 0x33:
            cpu->mem[cpu->I] = (cpu->V[X] / 100) % 10;
            cpu->mem[cpu->I+1] = (cpu->V[X] / 10) % 10;
            cpu->mem[cpu->I+2] = cpu->V[X] % 10;
            break;
        case 0x55:
            for (uint8_t i = 0; i <= X; ++i) {
                uint16_t index = cpu->I+i;
                if (index > 4096) ErrorExit("Program Error: Try to access out of bounds memory\n");
                cpu->mem[index] = cpu->V[i];
            }
            break;
        case 0x65:
            for (uint8_t i = 0; i <= X; ++i) {
                uint16_t index = cpu->I+i;
                if (index > 4096) ErrorExit("Program Error: Try to access out of bounds memory\n");
                cpu->V[i] = cpu->mem[index];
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
}

int main(int argc, char* argv[]) {
    char fonts_file[128];
    if (argc == 3) {
        if (strlen(argv[2]) > 128) {
            char buff[128];
            sprintf(buff, "Error: Fonts file name is too long\n");
            ErrorExit(buff);
        }
        sprintf(fonts_file, argv[2]);
    } else
    if (argc == 2) {
        sprintf(fonts_file, "chip8_fonts.bin\0");
    }
    else {
        Usage();
    }

    int file = open(argv[1], O_RDONLY);     if (file == -1) ErrorExit(argv[1]);
    chip8_t cpu;
    chip8_initialize(&cpu, file, fonts_file);

    // Start of the main loop
    while (1) {
        chip8_execute(&cpu);
        usleep(1200);
    }
}