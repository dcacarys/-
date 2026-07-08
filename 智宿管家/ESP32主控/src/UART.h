#ifndef UART_H
#define UART_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*uart_frame_cb_t)(const char* data, size_t len);

void UART_init(void);
void UART_set_frame_callback(uart_frame_cb_t cb);
void UART_feed(uint8_t b);
void UART_feed_buffer(const uint8_t* data, size_t len);

// UART 解析结果标志位与数据
extern volatile bool uart_voice_flag;
extern volatile bool uart_finger_flag;
extern volatile bool uart_servo_flag;

extern char uart_voice_text[128];
extern volatile int uart_finger_id;
extern volatile int uart_servo_angle;

#ifdef __cplusplus
}
#endif

#endif // UART_H

