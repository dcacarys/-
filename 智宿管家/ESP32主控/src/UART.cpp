#include "UART.h"
#include <string.h>
#include <stdlib.h>

// 简单的基于 '@' ... '@' 定界的帧解析器
// 规则：遇到第一个 '@' 开始采集，遇到下一个 '@' 结束并回调（允许空数据）

static char uart_buf[256];
static size_t uart_idx = 0;
static int uart_in_frame = 0;
static uart_frame_cb_t uart_cb = 0;

volatile bool uart_voice_flag = false;
volatile bool uart_finger_flag = false;
volatile bool uart_servo_flag = false;

char uart_voice_text[128] = {0};
volatile int uart_finger_id = -1;
volatile int uart_servo_angle = -1;

void UART_init(void) {
	uart_idx = 0;
	uart_in_frame = 0;
	uart_cb = 0;
	memset(uart_buf, 0, sizeof(uart_buf));

	uart_voice_flag = false;
	uart_finger_flag = false;
	uart_servo_flag = false;
	uart_finger_id = -1;
	uart_servo_angle = -1;
	memset(uart_voice_text, 0, sizeof(uart_voice_text));
}

void UART_set_frame_callback(uart_frame_cb_t cb) {
	uart_cb = cb;
}

static int uart_starts_with_ci(const char* s, const char* prefix) {
	while (*prefix && *s) {
		char a = *s;
		char b = *prefix;
		if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
		if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
		if (a != b) return 0;
		++s;
		++prefix;
	}
	return *prefix == '\0';
}

static const char* uart_skip_sep(const char* s) {
	if (*s == ':' || *s == '=') return s + 1;
	return s;
}

static void uart_parse_frame(const char* data, size_t len) {
	char tmp[256];
	if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
	memcpy(tmp, data, len);
	tmp[len] = '\0';

	// 允许格式：VOICE:文本 / VOICE=文本 / V:文本
	if (uart_starts_with_ci(tmp, "VOICE") || uart_starts_with_ci(tmp, "V")) {
		const char* p = tmp;
		if (uart_starts_with_ci(tmp, "VOICE")) p = tmp + 5;
		else if (uart_starts_with_ci(tmp, "V")) p = tmp + 1;
		p = uart_skip_sep(p);

		strncpy(uart_voice_text, p, sizeof(uart_voice_text) - 1);
		uart_voice_text[sizeof(uart_voice_text) - 1] = '\0';
		uart_voice_flag = true;
		return;
	}

	// 允许格式：FINGER:0-10 / F:0-10
	if (uart_starts_with_ci(tmp, "FINGER") || uart_starts_with_ci(tmp, "F")) {
		const char* p = tmp;
		if (uart_starts_with_ci(tmp, "FINGER")) p = tmp + 6;
		else if (uart_starts_with_ci(tmp, "F")) p = tmp + 1;
		p = uart_skip_sep(p);

		int v = atoi(p);
		if (v >= 0 && v <= 10) {
			uart_finger_id = v;
			uart_finger_flag = true;
		}
		return;
	}

	// 允许格式：SERVO:0-360 / S:0-360
	if (uart_starts_with_ci(tmp, "SERVO") || uart_starts_with_ci(tmp, "S")) {
		const char* p = tmp;
		if (uart_starts_with_ci(tmp, "SERVO")) p = tmp + 5;
		else if (uart_starts_with_ci(tmp, "S")) p = tmp + 1;
		p = uart_skip_sep(p);

		int v = atoi(p);
		if (v >= 0 && v <= 360) {
			uart_servo_angle = v;
			uart_servo_flag = true;
		}
		return;
	}
}

static void uart_handle_frame(void) {
	uart_parse_frame(uart_buf, uart_idx);
	if (uart_cb) {
		uart_cb(uart_buf, uart_idx);
	}
	uart_idx = 0;
	uart_in_frame = 0;
}

void UART_feed(uint8_t b) {
	if (b == '@') {
		if (uart_in_frame) {
			// 结束帧
			uart_handle_frame();
		} else {
			// 开始帧
			uart_in_frame = 1;
			uart_idx = 0;
		}
		return;
	}

	if (!uart_in_frame) {
		// 非帧内数据，忽略
		return;
	}

	if (uart_idx < sizeof(uart_buf)) {
		uart_buf[uart_idx++] = (char)b;
	} else {
		// 缓冲溢出：丢弃当前帧，重置状态
		uart_in_frame = 0;
		uart_idx = 0;
	}
}

void UART_feed_buffer(const uint8_t* data, size_t len) {
	for (size_t i = 0; i < len; ++i) UART_feed(data[i]);
}

