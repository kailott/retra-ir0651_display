#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <util/delay.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// ============================================================================
// РАСПИНОВКА ПО ВАШЕЙ ПЛАТЕ
// ============================================================================
// Кнопки: PC0 - PC4 (замыкаются на GND, активный уровень 0)
#define BTN_DDR     DDRC
#define BTN_PORT    PORTC
#define BTN_PIN     PINC
#define BTN_MASK    0x1F  // PC0..PC4

// Дисплей HD44780 (8-битный режим, RW сидит на GND)
// RS -> PB5, E -> PB4
// D0..D3 -> PB0..PB3
// D4..D7 -> PD4..PD7
#define LCD_CTRL_PORT PORTB
#define LCD_CTRL_DDR  DDRB
#define LCD_RS_PIN    PB5
#define LCD_E_PIN     PB4

// Настройки UART (2400 бод при кварце 7.3728 МГц -> UBRR = 191)
#define BAUD 2400
#define UBRR_VAL ((F_CPU / (16UL * BAUD)) - 1)

// ============================================================================
// ТАБЛИЦЫ ПЕРЕКОДИРОВКИ WINDOWS-1251 -> ЛАТИНИЦА И CGRAM (5x8)
// ============================================================================

typedef struct {
    uint8_t win1251_code; // Код символа в Windows-1251
    char fallback_char;   // Запасной символ ASCII, если все 8 слотов CGRAM заняты
    uint8_t bitmap[8];    // Растровая маска 5x8
} CyrGlyph;

const CyrGlyph cyr_glyphs[] PROGMEM = {
    {0x01, '^', {0x04, 0x0E, 0x15, 0x04, 0x04, 0x04, 0x04, 0x00}}, // Стрелка вверх (маршрут ↑)
    {0x06, '>', {0x10, 0x18, 0x1C, 0x1E, 0x1C, 0x18, 0x10, 0x00}}, // Треугольник Play (►)

    // Заглавные уникальные буквы
    {0xC1, '6', {0x1F, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E, 0x00}}, // Б
    {0xC3, 'r', {0x1F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00}}, // Г
    {0xC4, 'D', {0x06, 0x0A, 0x0A, 0x0A, 0x0A, 0x1F, 0x11, 0x00}}, // Д
    {0xC6, 'X', {0x15, 0x15, 0x0E, 0x04, 0x0E, 0x15, 0x15, 0x00}}, // Ж
    {0xC7, '3', {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E, 0x00}}, // З
    {0xC8, 'N', {0x11, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11, 0x00}}, // И
    {0xC9, 'N', {0x15, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11, 0x00}}, // Й
    {0xCB, 'L', {0x07, 0x09, 0x09, 0x09, 0x09, 0x09, 0x11, 0x00}}, // Л
    {0xCF, 'n', {0x1F, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00}}, // П
    {0xD3, 'Y', {0x11, 0x11, 0x11, 0x0F, 0x01, 0x11, 0x0E, 0x00}}, // У
    {0xD4, 'O', {0x0E, 0x15, 0x15, 0x15, 0x0E, 0x04, 0x04, 0x00}}, // Ф
    {0xD6, 'U', {0x12, 0x12, 0x12, 0x12, 0x12, 0x1F, 0x01, 0x00}}, // Ц
    {0xD7, '4', {0x11, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x01, 0x00}}, // Ч
    {0xD8, 'W', {0x15, 0x15, 0x15, 0x15, 0x15, 0x15, 0x1F, 0x00}}, // Ш
    {0xD9, 'W', {0x15, 0x15, 0x15, 0x15, 0x15, 0x1F, 0x01, 0x00}}, // Щ
    {0xDA, 'b', {0x18, 0x08, 0x0E, 0x09, 0x09, 0x09, 0x0E, 0x00}}, // Ъ
    {0xDB, 'b', {0x11, 0x11, 0x19, 0x15, 0x15, 0x15, 0x19, 0x00}}, // Ы
    {0xDC, 'b', {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E, 0x00}}, // Ь
    {0xDD, 'E', {0x0E, 0x11, 0x01, 0x07, 0x01, 0x11, 0x0E, 0x00}}, // Э
    {0xDE, 'O', {0x12, 0x15, 0x15, 0x1D, 0x15, 0x15, 0x12, 0x00}}, // Ю
    {0xDF, 'R', {0x0F, 0x11, 0x11, 0x0F, 0x05, 0x09, 0x11, 0x00}}, // Я

    // Строчные уникальные буквы
    {0xE1, '6', {0x06, 0x08, 0x1E, 0x11, 0x11, 0x11, 0x0E, 0x00}}, // б
    {0xE2, 'B', {0x00, 0x00, 0x1E, 0x11, 0x1E, 0x11, 0x1E, 0x00}}, // в
    {0xE3, 'r', {0x00, 0x00, 0x1F, 0x10, 0x10, 0x10, 0x10, 0x00}}, // г
    {0xE4, 'g', {0x00, 0x00, 0x06, 0x0A, 0x0A, 0x1F, 0x11, 0x00}}, // д
    {0xE6, 'x', {0x00, 0x00, 0x15, 0x0E, 0x04, 0x0E, 0x15, 0x00}}, // ж
    {0xE7, '3', {0x00, 0x00, 0x0E, 0x11, 0x06, 0x11, 0x0E, 0x00}}, // з
    {0xE8, 'u', {0x00, 0x00, 0x11, 0x13, 0x15, 0x19, 0x11, 0x00}}, // и
    {0xE9, 'u', {0x0A, 0x04, 0x11, 0x13, 0x15, 0x19, 0x11, 0x00}}, // й
    {0xEA, 'k', {0x00, 0x00, 0x11, 0x12, 0x1C, 0x12, 0x11, 0x00}}, // к
    {0xEB, 'n', {0x00, 0x00, 0x07, 0x09, 0x09, 0x09, 0x11, 0x00}}, // л
    {0xEC, 'm', {0x00, 0x00, 0x11, 0x1B, 0x15, 0x11, 0x11, 0x00}}, // м
    {0xED, 'H', {0x00, 0x00, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x00}}, // н
    {0xEF, 'n', {0x00, 0x00, 0x1F, 0x11, 0x11, 0x11, 0x11, 0x00}}, // п
    {0xF2, 'T', {0x00, 0x00, 0x1F, 0x04, 0x04, 0x04, 0x04, 0x00}}, // т
    {0xF4, 'o', {0x04, 0x04, 0x0E, 0x15, 0x15, 0x0E, 0x04, 0x00}}, // ф
    {0xF6, 'u', {0x00, 0x00, 0x12, 0x12, 0x12, 0x1F, 0x01, 0x00}}, // ц
    {0xF7, '4', {0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x00}}, // ч
    {0xF8, 'w', {0x00, 0x00, 0x15, 0x15, 0x15, 0x15, 0x1F, 0x00}}, // ш
    {0xF9, 'w', {0x00, 0x00, 0x15, 0x15, 0x15, 0x1F, 0x01, 0x00}}, // щ
    {0xFA, 'b', {0x00, 0x00, 0x18, 0x08, 0x0E, 0x09, 0x0E, 0x00}}, // ъ
    {0xFB, 'b', {0x00, 0x00, 0x11, 0x11, 0x19, 0x15, 0x19, 0x00}}, // ы
    {0xFC, 'b', {0x00, 0x00, 0x10, 0x10, 0x1E, 0x11, 0x1E, 0x00}}, // ь
    {0xFD, 'e', {0x00, 0x00, 0x0E, 0x11, 0x07, 0x11, 0x0E, 0x00}}, // э
    {0xFE, 'o', {0x00, 0x00, 0x12, 0x15, 0x1D, 0x15, 0x12, 0x00}}, // ю
    {0xFF, 'R', {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x05, 0x11, 0x00}}  // я
};
#define CYR_GLYPHS_COUNT (sizeof(cyr_glyphs) / sizeof(CyrGlyph))

// Быстрая проверка на полное визуальное совпадение с латиницей (экономим CGRAM)
static char map_exact_latin(uint8_t c) {
    switch (c) {
        case 0xC0: return 'A'; // А
        case 0xC2: return 'B'; // В
        case 0xC5: return 'E'; // Е
        case 0xA8: return 'E'; // Ё
        case 0xCA: return 'K'; // К
        case 0xCC: return 'M'; // М
        case 0xCD: return 'H'; // Н
        case 0xCE: return 'O'; // О
        case 0xD0: return 'P'; // Р
        case 0xD1: return 'C'; // С
        case 0xD2: return 'T'; // Т
        case 0xD5: return 'X'; // Х
        case 0xE0: return 'a'; // а
        case 0xE5: return 'e'; // е
        case 0xB8: return 'e'; // ё
        case 0xEE: return 'o'; // о
        case 0xF0: return 'p'; // р
        case 0xF1: return 'c'; // с
        case 0xF3: return 'y'; // у
        case 0xF5: return 'x'; // х
        case 0xB9: return '#'; // №
        default:   return 0;
    }
}

// ============================================================================
// ДРАЙВЕР LCD HD44780 (8-БИТНЫЙ РЕЖИМ: D0..D3 -> PB0..PB3, D4..D7 -> PD4..PD7)
// ============================================================================
static void lcd_pulse_enable(void) {
    LCD_CTRL_PORT |= (1 << LCD_E_PIN);
    _delay_us(2);
    LCD_CTRL_PORT &= ~(1 << LCD_E_PIN);
    _delay_us(50);
}

static void lcd_send_byte(uint8_t val, bool is_data) {
    // Выставляем младшие 4 бита (D0..D3) на PB0..PB3 и RS на PB5, не трогая остальные биты
    uint8_t pb = (PORTB & 0xC0) | (val & 0x0F);
    if (is_data) {
        pb |= (1 << LCD_RS_PIN);
    }
    PORTB = pb;

    // Выставляем старшие 4 бита (D4..D7) на PD4..PD7, не трогая PD0..PD3 (UART RX/TX!)
    PORTD = (PORTD & 0x0F) | (val & 0xF0);

    lcd_pulse_enable();
}

static void lcd_cmd(uint8_t cmd) {
    lcd_send_byte(cmd, false);
    if (cmd == 0x01 || cmd == 0x02) _delay_ms(2);
}

static void lcd_data(uint8_t data) {
    lcd_send_byte(data, true);
}

static void lcd_load_cgram(uint8_t slot, const uint8_t *progmem_bitmap) {
    slot &= 0x07;
    lcd_cmd(0x40 | (slot << 3));
    for (uint8_t i = 0; i < 8; i++) {
        lcd_data(pgm_read_byte(&progmem_bitmap[i]));
    }
}

static void lcd_init(void) {
    // PB0..PB3 (D0..D3), PB4 (E), PB5 (RS) на выход
    DDRB  |= 0x3F;
    PORTB &= ~0x3F;

    // PD4..PD7 (D4..D7) на выход (не трогаем PD0/PD1 UART)
    DDRD  |= 0xF0;
    PORTD &= ~0xF0;

    _delay_ms(50);

    // Инициализация HD44780 в 8-битном режиме
    lcd_cmd(0x38);
    _delay_ms(5);
    lcd_cmd(0x38);
    _delay_us(150);
    lcd_cmd(0x38);

    lcd_cmd(0x38); // 8 бит, 2 строки, шрифт 5x8
    lcd_cmd(0x0C); // Дисплей включен, курсор выключен
    lcd_cmd(0x06); // Автоинкремент курсора вправо
    lcd_cmd(0x01); // Очистка экрана
}

static void lcd_print_ascii_line(uint8_t row, const char *str) {
    lcd_cmd(row == 0 ? 0x80 : 0xC0);
    for (uint8_t i = 0; i < 16; i++) {
        if (*str) lcd_data(*str++);
        else      lcd_data(' ');
    }
}

// ============================================================================
// ДИНАМИЧЕСКИЙ РЕНДЕР БУФЕРА 32 СИМВОЛА С АВТО-ПОДГРУЗКОЙ CGRAM
// ============================================================================
static uint8_t screen_buf[32];
static volatile bool screen_dirty = false;

static void render_screen(void) {
    uint8_t cgram_used = 0;
    uint8_t cgram_map[8] = {0};
    uint8_t out_buf[32];

    for (uint8_t i = 0; i < 32; i++) {
        uint8_t c = screen_buf[i];

        // 1. Стандартные ASCII символы (0x20..0x7F)
        if (c >= 0x20 && c <= 0x7F) {
            out_buf[i] = c;
            continue;
        }

        // 2. Прямое совпадение с латиницей
        char exact = map_exact_latin(c);
        if (exact != 0) {
            out_buf[i] = (uint8_t)exact;
            continue;
        }

        // 3. Поиск символа в таблице CGRAM глифов
        int8_t glyph_idx = -1;
        for (uint8_t g = 0; g < CYR_GLYPHS_COUNT; g++) {
            if (pgm_read_byte(&cyr_glyphs[g].win1251_code) == c) {
                glyph_idx = g;
                break;
            }
        }

        if (glyph_idx < 0) {
            out_buf[i] = ' ';
            continue;
        }

        // 4. Проверяем, не загружен ли уже этот символ в CGRAM для текущего кадра
        int8_t slot_found = -1;
        for (uint8_t s = 0; s < cgram_used; s++) {
            if (cgram_map[s] == c) {
                slot_found = s;
                break;
            }
        }

        if (slot_found >= 0) {
            out_buf[i] = (uint8_t)slot_found;
        } else if (cgram_used < 8) {
            lcd_load_cgram(cgram_used, cyr_glyphs[glyph_idx].bitmap);
            cgram_map[cgram_used] = c;
            out_buf[i] = cgram_used;
            cgram_used++;
        } else {
            // Если все 8 слотов CGRAM заняты — ставим запасной латинский символ
            out_buf[i] = pgm_read_byte(&cyr_glyphs[glyph_idx].fallback_char);
        }
    }

    // Выводим 1-ю строку (позиции 0..15 -> DDRAM 0x80..0x8F)
    lcd_cmd(0x80);
    for (uint8_t i = 0; i < 16; i++) {
        lcd_data(out_buf[i]);
    }

// Выводим 2-ю строку (позиции 16..31 -> DDRAM 0xC0..0xCF)
lcd_cmd(0xC0);
for (uint8_t i = 16; i < 32; i++) {
lcd_data(out_buf[i]);
}
}
// ============================================================================
// UART (2400 БОД) + КОЛЬЦЕВОЙ БУФЕР ПРИЕМА И ПАРСЕР ПРОТОКОЛА
// ============================================================================
#define RX_BUF_SIZE 64
static volatile uint8_t rx_buf[RX_BUF_SIZE];
static volatile uint8_t rx_head = 0;
static volatile uint8_t rx_tail = 0;
ISR(USART_RX_vect) {
uint8_t data = UDR0;
uint8_t next = (rx_head + 1) & (RX_BUF_SIZE - 1);
if (next != rx_tail) {
rx_buf[rx_head] = data;
rx_head = next;
}
}
static void uart_init(void) {
UBRR0H = (uint8_t)(UBRR_VAL >> 8);
UBRR0L = (uint8_t)(UBRR_VAL & 0xFF);
UCSR0B = (1 << RXEN0) | (1 << TXEN0) | (1 << RXCIE0);
UCSR0C = (1 << UCSZ01) | (1 << UCSZ00); // 8 бит, без четности, 1 стоп-бит
}
static void uart_send_byte(uint8_t data) {
while (!(UCSR0A & (1 << UDRE0)));
UDR0 = data;
}
static void process_uart_protocol(void) {
static uint8_t state = 0;      // 0: ожидание данных/префикса, 1: ожидание адреса после 0x2F
static uint8_t cursor_pos = 0; // Позиция 0..31 в screen_buf
while (rx_tail != rx_head) {
uint8_t b = rx_buf[rx_tail];
rx_tail = (rx_tail + 1) & (RX_BUF_SIZE - 1);
if (state == 1) {
if (b < 32) {
cursor_pos = b;
}
state = 0;
continue;
}
if (b == 0x2F) {
state = 1;
} else if (b != 0x00) {
// Сквозная запись 0..31 (0..15 -> 1 строка, 16..31 -> 2 строка)
if (cursor_pos < 32) {
screen_buf[cursor_pos++] = b;
screen_dirty = true;
}
}
}
}
// ============================================================================
// ТАЙМЕР 1 МС И ОБРАБОТКА 5 КНОПОК (PC0 - PC4)
// ============================================================================
static volatile uint32_t sys_millis = 0;
ISR(TIMER0_COMPA_vect) {
sys_millis++;
}
static void timer0_init(void) {
// CTC режим, делитель 64: 7372800 / 64 = 115200 тиков/сек -> 115 тиков ~ 1 мс
TCCR0A = (1 << WGM01);
TCCR0B = (1 << CS01) | (1 << CS00);
OCR0A  = 114;
TIMSK0 = (1 << OCIE0A);
}
static void buttons_init(void) {
BTN_DDR  &= ~BTN_MASK; // Входы
BTN_PORT |= BTN_MASK;  // Внутренняя подтяжка к VCC
}
static void process_buttons(void) {
static uint8_t active_btn = 0xFF;     // Индекс нажатой кнопки (0..4) или 0xFF
static uint32_t press_time = 0;
static bool sent_1000ms = false;
static bool sent_1500ms = false;
static uint32_t last_poll = 0;
uint32_t now = sys_millis;
if ((now - last_poll) < 15) return; // Антидребезг 15 мс
last_poll = now;
uint8_t pins = (~BTN_PIN) & BTN_MASK; // Инвертируем: 1 = кнопка нажата
uint8_t current_btn = 0xFF;
for (uint8_t i = 0; i < 5; i++) {
if (pins & (1 << i)) {
current_btn = i;
break;
}
}
if (current_btn != 0xFF && active_btn == 0xFF) {
// Момент нажатия кнопки N (0..4)
active_btn = current_btn;
press_time = now;
sent_1000ms = false;
sent_1500ms = false;
uart_send_byte(active_btn); // Отправляем 0x00..0x04
} else if (current_btn == active_btn && active_btn != 0xFF) {
// Удержание кнопки
uint32_t held = now - press_time;
if (!sent_1000ms && held >= 1000) {
uart_send_byte(active_btn + 5); // Код N + 5 через 1.0 сек
sent_1000ms = true;
}
if (!sent_1500ms && held >= 1500) {
uart_send_byte(0xFF); // Код 0xFF через 1.5 сек
sent_1500ms = true;
}
} else if (current_btn == 0xFF && active_btn != 0xFF) {
// Отпускание кнопки
if (sent_1000ms || sent_1500ms) {
uart_send_byte(active_btn + 5); // Код N + 5 при отпускании после долгого нажатия
}
active_btn = 0xFF;
}
}
// ============================================================================
// ТОЧКА ВХОДА
// ============================================================================
int main(void) {
memset(screen_buf, ' ', sizeof(screen_buf));
buttons_init();
lcd_init();
uart_init();
timer0_init();
// Приветственная заставка на 5 секунд
lcd_print_ascii_line(0, "   RETRA HACK   ");
lcd_print_ascii_line(1, "   BY KAILOT2   ");
_delay_ms(5000);
// Очистка после заставки и включение прерываний
lcd_cmd(0x01);
sei();
uint32_t last_render = 0;
while (1) {
process_uart_protocol();
process_buttons();
// Обновляем экран не чаще чем раз в 40 мс
if (screen_dirty && (sys_millis - last_render >= 40)) {
screen_dirty = false;
last_render = sys_millis;
render_screen();
}
}
}