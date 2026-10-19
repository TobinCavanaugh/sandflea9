//
// Created by tobin on 2026-01-20.
//

#include "../include/util_cmd.h"
#include "../util/util_str.h"
#include "str_slice.h"

static bool is_numeric(const char *str, u32 len) {
    if (len == 0) return false;
    u32 i = 0;
    if (str[0] == '-' || str[0] == '+') {
        if (len == 1) return false;
        i = 1;
    }

    // Check for hex
    if (len > i + 2 && str[i] == '0' && (str[i + 1] == 'x' || str[i + 1] == 'X')) {
        for (u32 j = i + 2; j < len; j++) {
            char c = str[j];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
        }
        return true;
    }

    for (; i < len; i++) {
        if (str[i] < '0' || str[i] > '9') return false;
    }
    return true;
}


u8 cmd_word_eq(const cmd_word_t *word, const char *match) {
    if (!word || !match) return 0;
    str_view_t wv = cmd_word_view(word);
    str_view_t mv = str_view_from_c(match);
    return str_view_eq(wv, mv);
}

str_view_t cmd_word_view(const cmd_word_t *w) {
    if (!w) return str_view_from_parts(null, 0);
    return w->text;
}

// Changed allocator signature to size_t to match malloc, or you can cast malloc when calling
cmd_word_t *cmd_parse(const char *str, void *(*Alloc_Func)(u64)) {
    if (!str) return null;

    cmd_word_t *root = null;
    cmd_word_t *current = null;

    int i = 0;
    while (str[i] != '\0') {
        // Skip leading whitespace between tokens
        while (str[i] == ' ' || str[i] == '\t' || str[i] == '\r' || str[i] == '\n') {
            i++;
        }
        if (str[i] == '\0') break;

        const char *word_start = &str[i];
        bool inq = false;
        bool esc = false;

        while (str[i] != '\0') {
            char c = str[i];
            if (esc) {
                esc = false;
                i++;
                continue;
            }
            if (c == '\\') {
                esc = true;
                i++;
                continue;
            }
            if (c == '"') {
                inq = !inq;
                i++;
                continue;
            }
            if (!inq && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
                break;
            }
            i++;
        }

        u32 word_len = (u32)(&str[i] - word_start);
        if (word_len > 0) {
            cmd_word_t *node = Alloc_Func(sizeof(cmd_word_t));
            node->loc = (char *) word_start;
            node->len = word_len;
            node->text = str_view_from_parts(node->loc, node->len);
            node->val_type = CMD_WT_STR;
            node->next = null;

            // Numeric Parsing logic
            if (is_numeric(node->loc, node->len)) {
                node->val_type = CMD_WT_i64;
                u32 offset = 0;
                const char *ptr = node->loc;
                u32 len = node->len;

                if (ptr[0] == '-' || ptr[0] == '+') {
                    offset = 1;
                }

                if (len > offset + 2 && ptr[offset] == '0' && (ptr[offset + 1] == 'x' || ptr[offset + 1] == 'X')) {
                    i64 sign = (ptr[0] == '-') ? -1 : 1;
                    node->val_i64 = sign * sn_to_i64(ptr + offset + 2, len - offset - 2, 16);
                } else {
                    node->val_i64 = sn_to_i64(ptr, len, 10);
                }
            }

            if (!root) {
                root = node;
                current = node;
            } else {
                current->next = node;
                current = node;
            }
        }
    }

    return root;
}

u0 cmd_parse_free(cmd_word_t *root, void (*Free_Func)(void *)) {
    cmd_word_t *next = root;
    while (next != null) {
        cmd_word_t *tmp = next->next;
        Free_Func(next);
        next = tmp;
    }
}
