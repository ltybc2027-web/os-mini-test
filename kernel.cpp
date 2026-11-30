#include <stdint.h>

// надёжная запись байта в порт: %b0 = младший байт, %w1 = 16-битный порт
static inline void outb(uint16_t port, uint8_t val) {
    asm volatile("outb %b0, %w1" : : "a"(val), "d"(port));
}

// требует проверки
/*
static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    asm volatile("inb %w1, %b0" : "=a" (ret) : "Nd"(port) 
    return ret;
}
*/
namespace serial {
    void init() {
        outb(0x3F8 + 1, 0);   // прерывания off
        outb(0x3F8 + 3, 0x03); // 8 бит, 1 стоп-бит
    }

    void putc(char c) {
        outb(0x3F8, (uint8_t)c);
    }

    void puts(const char* s) {
        while (*s) putc(*s++);
    }
}

namespace vga {
    constexpr int W = 80;
    constexpr int H = 25;
    volatile uint16_t* const buffer = (volatile uint16_t*)0xB8000;

    enum color : uint8_t {
        black = 0, blue = 1, green = 2, cyan = 3,
        red = 4, magenta = 5, brown = 6, light_gray = 7
    };

    inline uint16_t entry(char c, uint8_t fg, uint8_t bg) {
        return (uint16_t)c | (uint16_t)(fg | (bg << 4)) << 8;
    }

    static int cur_x = 0;
    static int cur_y = 0;

    void clear() {
        for (int i = 0; i < W * H; ++i)
            buffer[i] = entry(' ', light_gray, black);
        cur_x = cur_y = 0;
    }

    void scroll() {
        for (int i = 0; i < W * (H - 1); ++i)
            buffer[i] = buffer[i + W];
        for (int i = W * (H - 1); i < W * H; ++i)
            buffer[i] = entry(' ', light_gray, black);
        cur_y = H - 1;
    }

    void putc(char c) {
        if (c == '\n') { cur_x = 0; ++cur_y; }
        else {
            buffer[cur_y * W + cur_x] = entry(c, light_gray, black);
            if (++cur_x >= W) { cur_x = 0; ++cur_y; }
        }
        if (cur_y >= H) scroll();
    }

    void puts(const char* s) {
        while (*s) putc(*s++);
    }
}

// требует проверки 
/*
namespace keyboard {
    // Таблица: сканкод (без нажатого Shift) -> ASCII.
    // 0 = символ не обрабатываем.
    const char scancode_map[128] = {
        0,   0,   '1', '2', '3', '4', '5', '6', '7', '8', // 0-9
        '9', '0', '-', '=', '\b',                        // 10-14: Backspace = 14!
        '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o',
        'p', '[', ']', '\n',                             // 28: Enter
        0,   'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l',
        ';', '\'', '`', 0,   '\\', 'z', 'x', 'c', 'v', 'b',
        'n', 'm', ',', '.', '/', 0,   '*', 0,   ' ',     // 57: пробел
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };

    // Возвращает символ или 0, если новой клавиши нет.
     char getc() {
        if ((inb(0x64) & 1) == 0)   // бит 0 статуса: буфер пуст?
            return 0;

        uint8_t sc = inb(0x60);     // забираем сканкод

        if (sc & 0x80)              // старший бит = клавиша отпущена
            return 0;

        if (sc >= 128)
            return 0;

        return scancode_map[sc];
    }
}

namespace shell {
    constexpr int BUF_SIZE = 128;
    char buf[BUF_SIZE];
    int pos = 0;

    // Сравнение строк (libc нет — пишем свою)
    bool streq(const char* a, const char* b) {
        while (*a && *b) {
            if (*a != *b) return false;
            ++a; ++b;
        }
        return *a == *b;
    }

    void cmd_help() {
        vga::puts("Commands:\n");
        vga::puts("  help        - this list\n");
        vga::puts("  echo <text> - print text\n");
        vga::puts("  clear       - clear screen\n");
        vga::puts("  ver         - kernel version\n");
    }

    void cmd_ver() {
        vga::puts("MyOS v0.2 (multiboot, VGA text mode)\n");
    }

    void run(const char* line) {
        // Отделяем команду от аргумента по первому пробелу
        char cmd[BUF_SIZE];
        const char* arg = 0;
        int i = 0;
        while (line[i] && line[i] != ' ') { cmd[i] = line[i]; ++i; }
        cmd[i] = '\0';
        if (line[i] == ' ') arg = line + i + 1;

        if (streq(cmd, "help"))       cmd_help();
        else if (streq(cmd, "clear")) vga::clear();
        else if (streq(cmd, "ver"))   cmd_ver();
        else if (streq(cmd, "echo")) {
            if (arg && *arg) vga::puts(arg);
            else vga::puts("echo: no argument");
            vga::putc('\n');
        }
        else if (cmd[0] != '\0') {
            vga::puts("unknown command: ");
            vga::puts(cmd);
            vga::putc('\n');
        }
    }

    // Вызывать из главного цикла ядра
    void update() {
        char c = keyboard::getc();
        if (c == 0) return;          // новых нажатий нет

        if (c == '\n') {             // Enter: строка готова
            vga::putc('\n');
            buf[pos] = '\0';
            run(buf);
            pos = 0;
            vga::puts("> ");
        } else if (c == '\b') {      // Backspace
            if (pos > 0) {
                --pos;
                vga::putc('\b');
                vga::putc(' ');
                vga::putc('\b');
            }
        } else if (pos < BUF_SIZE - 1) {
            buf[pos++] = c;
            vga::putc(c);            // эхо символа на экран
        }
    }
}
*/

extern "C" void kernel_main() {
    serial::init();
    serial::puts("[serial] kernel started\n");

    vga::clear();
    vga::puts("=== My OS ===\n\n");
    vga::puts("Console output works!\n");

    for (int i = 1; i <= 30; ++i) {
        vga::puts("line ");
        char buf[16]; int n = i, pos = 0;
        char tmp[16]; int t = 0;
        while (n > 0) { tmp[t++] = '0' + n % 10; n /= 10; }
        while (t > 0) buf[pos++] = tmp[--t];
        buf[pos] = 0;
        vga::puts(buf);
        vga::puts("\n");
    }

    serial::puts("[serial] done\n");
}

