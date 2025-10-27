#include "protocol.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define FRAME_MARKER 0x7E       // Маркер кадра: 01111110
#define MAX_INPUT_BITS (MAX_MESSAGE_LEN * 9)


int write_message(FILE* stream, const void *buf, size_t nbyte) {
    const uint8_t *bytes = (const uint8_t *)buf;
    if (putc(FRAME_MARKER, stream) == EOF) {
        fprintf(stderr, "Error when writing the start marker\n");
        return EOF;
    }
    if (nbyte == 0) {
        if (putc(FRAME_MARKER, stream) == EOF) {
            fprintf(stderr, "Error when writing the end marker\n");
            return EOF;
        }
        return 0;
    }
    uint8_t output_byte = 0;
    int bit_position = 7;
    int consecutive_ones = 0;

    for (size_t i = 0; i < nbyte; i++) {
        uint8_t byte = bytes[i];

        for (int j = 7; j >= 0; j--) {
            int bit = (byte >> j) & 1;

            if (bit == 1) {
                output_byte |= (1 << bit_position);
                consecutive_ones++;
            } else {
                output_byte &= ~(1 << bit_position);
                consecutive_ones = 0;
            }

            bit_position--;

            if (bit_position < 0) {
                if (putc(output_byte, stream) == EOF) {
                    fprintf(stderr, "Error when writing data\n");
                    return EOF;
                }
                output_byte = 0;
                bit_position = 7;
            }

            if (consecutive_ones == 5) {
                consecutive_ones = 0;

                output_byte &= ~(1 << bit_position);
                bit_position--;

                if (bit_position < 0) {
                    if (putc(output_byte, stream) == EOF) {
                        fprintf(stderr, "Error when writing bit stuffing\n");
                        return EOF;
                    }
                    output_byte = 0;
                    bit_position = 7;
                }
            }
        }
    }
    
    output_byte &= ~(1 << bit_position);
    bit_position--;
    if (bit_position < 0) {
        if (putc(output_byte, stream) == EOF) {
            fprintf(stderr, "Error when writing the end marker\n");
            return EOF;
        }
        output_byte = 0;
        bit_position = 7;
    }

    for (int i = 0; i < 6; i++) {
        output_byte |= (1 << bit_position);
        bit_position--;
        if (bit_position < 0) {
            if (putc(output_byte, stream) == EOF) {
                fprintf(stderr, "Error when writing the end marker\n");
                return EOF;
            }
            output_byte = 0;
            bit_position = 7;
        }
    }

    output_byte &= ~(1 << bit_position);
    bit_position--;
    if (bit_position < 0) {
        if (putc(output_byte, stream) == EOF) {
            fprintf(stderr, "rror when writing the end marker\n");
            return EOF;
        }
        output_byte = 0;
        bit_position = 7;
    }

    if (bit_position != 7) {
        while (bit_position >= 0) {
            output_byte |= (1 << bit_position);
            bit_position--;
        }
        
        if (putc(output_byte, stream) == EOF) {
            fprintf(stderr, "Error when writing the extension\n");
            return EOF;
        }
    }
    
    return (int)nbyte;
}

int read_message(FILE *stream, void *buf) {
    uint8_t *output_buffer = (uint8_t *)buf;
    memset(output_buffer, 0, MAX_MESSAGE_LEN);

    int current_byte = 0;
    int current_bit_pos = 8;

    int state = 0;
    while (state < 8) {
        if (current_bit_pos >= 8) {
            int c = getc(stream);
            if (c == EOF) {
                fprintf(stderr, "EOF before start marker\n");
                return EOF;
            }
            current_byte = c;
            current_bit_pos = 0;
        }

        uint8_t bit = (current_byte >> (7 - current_bit_pos)) & 1;
        current_bit_pos++;

        if (state == 0) {
            if (bit == 1) {
                continue;
            } else {
                state = 1;
            }
        } else {
            uint8_t expected_bit = (FRAME_MARKER >> (7 - state)) & 1;
            if (bit != expected_bit) {
                fprintf(stderr, "Invalid start marker\n");
                return EOF;
            }
            state++;
        }
    }

    uint8_t end_window = 0;
    uint8_t input_bits[MAX_INPUT_BITS];
    size_t input_bit_count = 0;
    int end_found = 0;

    while (!end_found) {
        if (current_bit_pos >= 8) {
            int c = getc(stream);
            if (c == EOF) {
                fprintf(stderr, "EOF before end marker\n");
                return EOF;
            }
            current_byte = c;
            current_bit_pos = 0;
        }

        uint8_t bit = (current_byte >> (7 - current_bit_pos)) & 1;
        current_bit_pos++;

        if (input_bit_count >= MAX_INPUT_BITS) {
            fprintf(stderr, "Input too long\n");
            return EOF;
        }
        input_bits[input_bit_count++] = bit;

        end_window = (end_window << 1) | bit;
        if ((end_window & 0xFF) == FRAME_MARKER) {
            end_found = 1;
            input_bit_count -= 8;
        }
    }

    for (int i = current_bit_pos; i < 8; i++) {
        if (((current_byte >> (7 - i)) & 1) != 1) {
            fprintf(stderr, "Invalid padding after end marker\n");
            return EOF;
        }
    }

    uint8_t decoded_bits[MAX_MESSAGE_LEN * 8];
    size_t data_bit_count = 0;
    int ones_count = 0;

    for (size_t i = 0; i < input_bit_count; i++) {
        if (ones_count == 5) {
            if (input_bits[i] != 0) {
                fprintf(stderr, "Missing stuffing bit after 5 consecutive ones\n");
                return EOF;
            }
            ones_count = 0;
            continue;
        }

        if (input_bits[i] == 1) {
            ones_count++;
        } else {
            ones_count = 0;
        }

        if (data_bit_count >= MAX_MESSAGE_LEN * 8) {
            fprintf(stderr, "Data exceeds maximum length\n");
            return EOF;
        }
        decoded_bits[data_bit_count++] = input_bits[i];
    }

    if (data_bit_count % 8 != 0) {
        fprintf(stderr, "Data length is not a multiple of 8\n");
        return EOF;
    }
    size_t byte_count = data_bit_count / 8;
    for (size_t i = 0; i < byte_count; i++) {
        uint8_t byte = 0;
        for (int j = 0; j < 8; j++) {
            byte = (byte << 1) | decoded_bits[i * 8 + j];
        }
        output_buffer[i] = byte;
    }

    return byte_count;
}
