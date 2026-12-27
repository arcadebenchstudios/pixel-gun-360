#ifndef PG3D_FONT_H
#define PG3D_FONT_H

#include <stdint.h>

// Decodes one UTF-8 codepoint from *p and advances *p.
static inline uint32_t pg3d_utf8_next(const char **p)
{
	const uint8_t *s = (const uint8_t *)*p;
	if (*s == 0) return 0;
	if (s[0] < 0x80u) { *p += 1; return s[0]; }
	if ((s[0] & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u) {
		*p += 2;
		return ((uint32_t)(s[0] & 0x1Fu) << 6) | (uint32_t)(s[1] & 0x3Fu);
	}
	if ((s[0] & 0xF0u) == 0xE0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u) {
		*p += 3;
		return ((uint32_t)(s[0] & 0x0Fu) << 12) | ((uint32_t)(s[1] & 0x3Fu) << 6) | (uint32_t)(s[2] & 0x3Fu);
	}
	*p += 1;
	return '?';
}

static inline int32_t pg3d_utf8_strlen(const char *s)
{
	int32_t n = 0;
	while (s && *s) { (void)pg3d_utf8_next(&s); n++; }
	return n;
}

// Writes 10 bitmap rows (5 bits wide, MSB=left) into out[0..9]:
//   rows 0..1: upper diacritics (acute, grave, circumflex, tilde, diaeresis, breve)
//   rows 2..8: standard 5x7 uppercase glyph body
//   row  9:    lower diacritic (cedilla)
static inline void pg3d_glyph_rows(uint32_t cp, uint8_t out[10])
{
	for (int i = 0; i < 10; i++) out[i] = 0;

	static const uint8_t digits[10][7] = {
		{14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,6,8,16,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},
		{31,16,30,1,1,17,14},{14,16,30,17,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,2,12}
	};
	static const uint8_t alpha[26][7] = {
		{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
		{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,14},{17,17,17,31,17,17,17},
		{14,4,4,4,4,4,14},{7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
		{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
		{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
		{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,27,17},{17,17,10,4,10,17,17},
		{17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
	};
	// Russian Cyrillic uppercase (U+0410..U+042F, 32 glyphs)
	static const uint8_t cyr[32][7] = {
		{14,17,17,31,17,17,17}, // А
		{31,16,16,30,17,17,30}, // Б
		{30,17,17,30,17,17,30}, // В
		{31,16,16,16,16,16,16}, // Г
		{6,10,10,10,10,31,17},  // Д
		{31,16,16,30,16,16,31}, // Е
		{21,21,14,4,14,21,21},  // Ж
		{14,17,1,6,1,17,14},    // З
		{17,17,19,21,25,17,17}, // И
		{17,17,19,21,25,17,17}, // Й (breve added above)
		{17,18,20,24,20,18,17}, // К
		{7,9,9,9,9,9,17},       // Л
		{17,27,21,21,17,17,17}, // М
		{17,17,17,31,17,17,17}, // Н
		{14,17,17,17,17,17,14}, // О
		{31,17,17,17,17,17,17}, // П
		{30,17,17,30,16,16,16}, // Р
		{14,17,16,16,16,17,14}, // С
		{31,4,4,4,4,4,4},       // Т
		{17,17,17,10,4,8,16},   // У
		{14,21,21,14,4,4,4},    // Ф
		{17,17,10,4,10,17,17},  // Х
		{17,17,17,17,17,31,1},  // Ц
		{17,17,17,15,1,1,1},    // Ч
		{17,17,17,21,21,21,31}, // Ш
		{17,17,17,21,21,31,1},  // Щ
		{24,8,8,14,9,9,14},     // Ъ
		{17,17,29,19,19,19,29}, // Ы
		{16,16,16,30,17,17,30}, // Ь
		{30,1,1,15,1,1,30},     // Э
		{18,21,21,29,21,21,18}, // Ю
		{15,17,17,15,5,9,17},   // Я
	};

	const uint8_t *body = 0;
	// Fold lowercase ASCII and accented Latin-1 to uppercase
	if (cp >= 'a' && cp <= 'z') cp -= 32u;
	if (cp >= 0xE0u && cp <= 0xFDu && cp != 0xF7u) cp -= 32u;
	// Fold lowercase Russian Cyrillic to uppercase
	if (cp >= 0x0430u && cp <= 0x044Fu) cp -= 32u;
	if (cp == 0x0451u) cp = 0x0401u; // ё -> Ё

	if (cp >= '0' && cp <= '9') body = digits[cp - '0'];
	else if (cp >= 'A' && cp <= 'Z') body = alpha[cp - 'A'];
	else if (cp >= 0x0410u && cp <= 0x042Fu) {
		body = cyr[cp - 0x0410u];
		if (cp == 0x0419u) { out[0] = 10; out[1] = 4; } // Й breve
	} else if (cp == 0x0401u) {
		body = cyr[5]; // Е
		out[0] = 10; // Ё diaeresis
	} else {
		// Portuguese Latin-1 accented uppercase glyphs
		switch (cp) {
			case 0xC0u: body = alpha['A' - 'A']; out[0] = 8;  out[1] = 4; break; // À
			case 0xC1u: body = alpha['A' - 'A']; out[0] = 2;  out[1] = 4; break; // Á
			case 0xC2u: body = alpha['A' - 'A']; out[0] = 4;  out[1] = 10; break; // Â
			case 0xC3u: body = alpha['A' - 'A']; out[0] = 10; out[1] = 20; break; // Ã
			case 0xC7u: body = alpha['C' - 'A']; out[9] = 4; break; // Ç
			case 0xC9u: body = alpha['E' - 'A']; out[0] = 2;  out[1] = 4; break; // É
			case 0xCAu: body = alpha['E' - 'A']; out[0] = 4;  out[1] = 10; break; // Ê
			case 0xCDu: body = alpha['I' - 'A']; out[0] = 2;  out[1] = 4; break; // Í
			case 0xD3u: body = alpha['O' - 'A']; out[0] = 2;  out[1] = 4; break; // Ó
			case 0xD4u: body = alpha['O' - 'A']; out[0] = 4;  out[1] = 10; break; // Ô
			case 0xD5u: body = alpha['O' - 'A']; out[0] = 10; out[1] = 20; break; // Õ
			case 0xDAu: body = alpha['U' - 'A']; out[0] = 2;  out[1] = 4; break; // Ú
			default: break;
		}
	}

	if (body) {
		for (int r = 0; r < 7; r++) out[2 + r] = body[r];
		return;
	}

	static const uint8_t p_dash[7]   = {0,0,0,31,0,0,0};
	static const uint8_t p_colon[7]  = {0,4,4,0,4,4,0};
	static const uint8_t p_slash[7]  = {1,2,2,4,8,8,16};
	static const uint8_t p_dot[7]    = {0,0,0,0,0,4,4};
	static const uint8_t p_excl[7]   = {4,4,4,4,4,0,4};
	static const uint8_t p_q[7]      = {14,17,1,2,4,0,4};
	static const uint8_t p_lt[7]     = {2,4,8,16,8,4,2};
	static const uint8_t p_gt[7]     = {8,4,2,1,2,4,8};
	static const uint8_t p_lparen[7] = {2,4,8,8,8,4,2};
	static const uint8_t p_rparen[7] = {8,4,2,2,2,4,8};
	static const uint8_t p_lbr[7]    = {14,8,8,8,8,8,14};
	static const uint8_t p_rbr[7]    = {14,2,2,2,2,2,14};
	static const uint8_t p_pipe[7]   = {4,4,4,4,4,4,4};
	static const uint8_t p_amp[7]    = {12,18,20,8,21,18,13};
	static const uint8_t p_plus[7]   = {0,4,4,31,4,4,0};
	static const uint8_t p_comma[7]  = {0,0,0,0,4,4,8};
	static const uint8_t p_pct[7]    = {25,26,2,4,8,11,19};
	static const uint8_t p_eq[7]     = {0,0,31,0,31,0,0};
	static const uint8_t p_under[7]  = {0,0,0,0,0,0,31};
	const uint8_t *punct = 0;
	switch (cp) {
		case '-': punct = p_dash; break;
		case ':': punct = p_colon; break;
		case '/': punct = p_slash; break;
		case '.': punct = p_dot; break;
		case '!': punct = p_excl; break;
		case '?': punct = p_q; break;
		case '<': punct = p_lt; break;
		case '>': punct = p_gt; break;
		case '(': punct = p_lparen; break;
		case ')': punct = p_rparen; break;
		case '[': punct = p_lbr; break;
		case ']': punct = p_rbr; break;
		case '|': punct = p_pipe; break;
		case '&': punct = p_amp; break;
		case '+': punct = p_plus; break;
		case ',': punct = p_comma; break;
		case '%': punct = p_pct; break;
		case '=': punct = p_eq; break;
		case '_': punct = p_under; break;
		default: break;
	}
	if (punct) {
		for (int r = 0; r < 7; r++) out[2 + r] = punct[r];
	}
}

#endif
