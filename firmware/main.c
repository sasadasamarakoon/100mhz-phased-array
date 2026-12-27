/*
 * Phased Array Relay Sequencer - AVR-C (avr-gcc / avrdude, no Arduino core)
 * ---------------------------------------------------------------------
 * Plain AVR C rewrite of the combined-mode + RSSI auto-scan firmware,
 * for flashing the bare ATmega328P directly via a USB ISP programmer
 * and avrdude -- no Arduino bootloader, no Arduino framework.
 *
 * Behavior matches relay_combined_modes_control.ino:
 *   - 3 relays, independently switchable -> 8 combined states (0-7)
 *   - AUTO SCAN measures RSSI (ADC0 / PC0) at all 8 states, locks onto
 *     the strongest; runs once automatically at power-up
 *   - Tap switch (PD7, pulled up, active-low) cycles 0->1->...->7->0
 *   - Serial commands at 9600 baud: "0".."7", "A"/"AUTO", "STATUS"
 *
 * *** SET F_CPU BELOW to match your actual fuse/oscillator setup. ***
 * ATmega328P factory default is the internal 8MHz RC oscillator. Only
 * use 16000000UL if you've installed an external crystal AND set the
 * fuses accordingly -- this was still unresolved in the schematic
 * notes, so confirm it before trusting exact UART timing.
 *
 * Typical build & flash (adjust programmer/port as needed):
 *   avr-gcc -mmcu=atmega328p -DF_CPU=8000000UL -Os -o firmware.elf relay_combined_modes_avr.c
 *   avr-objcopy -O ihex firmware.elf firmware.hex
 *   avrdude -c usbasp -p m328p -U flash:w:firmware.hex:i
 */

#ifndef F_CPU
#define F_CPU 8000000UL
#endif

#include <avr/io.h>
#include <util/delay.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#define BAUD 9600UL
#define UBRR_VALUE ((F_CPU / 16UL / BAUD) - 1)

#define RELAY1_PIN PD2
#define RELAY2_PIN PD3
#define RELAY3_PIN PD4
#define BUTTON_PIN PD7

#define RELAY_SETTLE_MS 15
#define RF_SETTLE_MS    5
#define DEBOUNCE_MS     40
#define RSSI_SAMPLES    16
#define NUM_STATES      8

static uint8_t currentState = 0;
static uint16_t lastRSSI[NUM_STATES] = {0, 0, 0, 0, 0, 0, 0, 0};

/* ---------------- UART ---------------- */
static void uart_init(void) {
    UBRR0H = (uint8_t)(UBRR_VALUE >> 8);
    UBRR0L = (uint8_t)(UBRR_VALUE);
    UCSR0B = (1 << RXEN0) | (1 << TXEN0);
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);   /* 8N1 */
}

static void uart_putc(char c) {
    while (!(UCSR0A & (1 << UDRE0)));
    UDR0 = c;
}

static void uart_puts(const char *s) {
    while (*s) uart_putc(*s++);
}

static void uart_put_uint(uint16_t v) {
    char buf[6];
    itoa(v, buf, 10);
    uart_puts(buf);
}

static uint8_t uart_available(void) {
    return (UCSR0A & (1 << RXC0)) != 0;
}

static char uart_getc(void) {
    while (!(UCSR0A & (1 << RXC0)));
    return UDR0;
}

/* ---------------- ADC ---------------- */
static void adc_init(void) {
    /* AREF is hard-wired to VCC on this board -> external reference
       mode (REFS1:0 = 00), NOT the internal AVCC option (REFS1:0 = 01),
       to avoid driving AREF from two sources at once. */
    ADMUX = 0;   /* REFS1:0 = 00 (external AREF), channel 0 (ADC0 / PC0) */
#if F_CPU == 16000000UL
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0); /* /128 -> 125kHz */
#else
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);                /* /64  -> 125kHz @ 8MHz */
#endif
}

static uint16_t adc_read(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC));
    return ADC;
}

static uint16_t readRSSI(void) {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < RSSI_SAMPLES; i++) {
        sum += adc_read();
        _delay_ms(1);
    }
    return (uint16_t)(sum / RSSI_SAMPLES);
}

/* ---------------- Relay control ---------------- */
static void applyState(uint8_t stateIndex) {
    if (stateIndex & 0x01) PORTD |= (1 << RELAY1_PIN); else PORTD &= ~(1 << RELAY1_PIN);
    if (stateIndex & 0x02) PORTD |= (1 << RELAY2_PIN); else PORTD &= ~(1 << RELAY2_PIN);
    if (stateIndex & 0x04) PORTD |= (1 << RELAY3_PIN); else PORTD &= ~(1 << RELAY3_PIN);
    _delay_ms(RELAY_SETTLE_MS);
}

static void printState(uint8_t stateIndex) {
    uart_puts("State ");
    uart_put_uint(stateIndex);
    uart_puts(" (R1=");
    uart_puts((stateIndex & 0x01) ? "ON " : "off");
    uart_puts(", R2=");
    uart_puts((stateIndex & 0x02) ? "ON " : "off");
    uart_puts(", R3=");
    uart_puts((stateIndex & 0x04) ? "ON" : "off");
    uart_puts(")  |  RSSI = ");
    uart_put_uint(lastRSSI[stateIndex]);
    uart_puts("\r\n");
}

/* ---------------- Auto scan ---------------- */
static void autoScan(void) {
    uart_puts("=== AUTO SCAN (8 states) ===\r\n");
    uint8_t bestState = 0;
    int32_t bestValue = -1;

    for (uint8_t s = 0; s < NUM_STATES; s++) {
        applyState(s);
        _delay_ms(RF_SETTLE_MS);
        lastRSSI[s] = readRSSI();

        uart_puts("  ");
        printState(s);

        if ((int32_t)lastRSSI[s] > bestValue) {
            bestValue = lastRSSI[s];
            bestState = s;
        }
    }

    currentState = bestState;
    applyState(currentState);

    uart_puts("AUTO -> best = State ");
    uart_put_uint(bestState);
    uart_puts(" (RSSI = ");
    uart_put_uint((uint16_t)bestValue);
    uart_puts(")\r\n");
}

/* ---------------- Command processing ---------------- */
static void processCommand(char *cmd) {
    for (char *p = cmd; *p; p++) *p = (char)toupper((unsigned char)*p);

    size_t len = strlen(cmd);

    if (len == 1 && cmd[0] >= '0' && cmd[0] <= '7') {
        currentState = (uint8_t)(cmd[0] - '0');
        applyState(currentState);
        _delay_ms(RF_SETTLE_MS);
        lastRSSI[currentState] = readRSSI();
        uart_puts("[Serial] ");
        printState(currentState);
    } else if (strcmp(cmd, "A") == 0 || strcmp(cmd, "AUTO") == 0) {
        autoScan();
    } else if (strcmp(cmd, "STATUS") == 0) {
        printState(currentState);
    } else if (len > 0) {
        uart_puts("Unknown command: ");
        uart_puts(cmd);
        uart_puts("\r\n");
    }
}

/* ---------------- Button (polled debounce, ~1ms tick from main loop) ---------------- */
static void handleButton(void) {
    static uint8_t lastReading = 1;   /* idle = HIGH (pulled up) */
    static uint8_t stableState = 1;
    static uint16_t debounceCounter = 0;

    uint8_t reading = (PIND & (1 << BUTTON_PIN)) ? 1 : 0;

    if (reading != lastReading) {
        debounceCounter = 0;
    } else if (debounceCounter < 0xFFFF) {
        debounceCounter++;
    }

    if (debounceCounter == DEBOUNCE_MS) {
        if (reading != stableState) {
            stableState = reading;
            if (stableState == 0) {   /* pressed, active-low */
                currentState = (uint8_t)((currentState + 1) % NUM_STATES);
                applyState(currentState);
                _delay_ms(RF_SETTLE_MS);
                lastRSSI[currentState] = readRSSI();
                uart_puts("[Button] ");
                printState(currentState);
            }
        }
    }

    lastReading = reading;
}

int main(void) {
    DDRD |= (1 << RELAY1_PIN) | (1 << RELAY2_PIN) | (1 << RELAY3_PIN);
    DDRD &= ~(1 << BUTTON_PIN);
    PORTD |= (1 << BUTTON_PIN);       /* internal pull-up on the tap switch */

    uart_init();
    adc_init();

    uart_puts("Ready. Send 0-7, A (auto), or STATUS. Tap switch cycles 0->7->0.\r\n");

    autoScan();

    char cmdBuf[16];
    uint8_t cmdLen = 0;

    while (1) {
        handleButton();

        if (uart_available()) {
            char c = uart_getc();
            if (c == '\n' || c == '\r') {
                if (cmdLen > 0) {
                    cmdBuf[cmdLen] = '\0';
                    processCommand(cmdBuf);
                    cmdLen = 0;
                }
            } else if (cmdLen < sizeof(cmdBuf) - 1) {
                cmdBuf[cmdLen++] = c;
            }
        }

        _delay_ms(1);   /* paces the button debounce counter above */
    }
}