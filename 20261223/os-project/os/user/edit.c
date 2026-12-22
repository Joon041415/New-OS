/* edit <파일>: 간단한 전체 화면 텍스트 편집기 (nano 와 비슷하게 쓴다)
 *   방향키/Home/End/PgUp/PgDn 이동, 글자 입력, Backspace/Delete, Enter, Tab(공백 4칸)
 *   Ctrl+S 저장    Ctrl+X 종료 (수정했으면 저장할지 물어봄)
 * 화면은 시스템콜 putat() 으로 직접 그린다 (스크롤이 없고 매번 전체를 다시 그린다). */
#include "ulib.h"

#define MAXTEXT   8192            /* 파일시스템의 파일 최대 크기 */
#define TEXT_ROWS 23              /* 화면 1~23 줄이 본문, 24 줄이 상태 표시줄 */
#define STATUS_Y  24
#define SCR_W     80

static char text[MAXTEXT + 1];
static int len, cur;              /* 글자 수, 커서 위치(글자 인덱스) */
static int top, left;             /* 화면 맨 윗줄 번호, 가로 스크롤 */
static int modified;
static char path[PATH_MAX];
static char msg[64];              /* 상태 표시줄에 잠깐 보일 안내 */

/* ---------------- 문자열 만들기 도우미 ---------------- */

static int put(char *dst, int pos, const char *s) {
    while (*s && pos < SCR_W)
        dst[pos++] = *s++;
    return pos;
}

static int put_dec(char *dst, int pos, int v) {
    char t[12];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n && pos < SCR_W)
        dst[pos++] = t[--n];
    return pos;
}

static void set_msg(const char *s) {
    int i = 0;
    while (s[i] && i < (int)sizeof(msg) - 1) {
        msg[i] = s[i];
        i++;
    }
    msg[i] = 0;
}

static void set_msg_num(const char *a, int n, const char *b) {
    char tmp[SCR_W + 1];
    memset(tmp, 0, sizeof(tmp));
    int p = put(tmp, 0, a);
    p = put_dec(tmp, p, n);
    put(tmp, p, b);
    set_msg(tmp);
}

/* ---------------- 텍스트 버퍼 ---------------- */

static int nlines(void) {
    int n = 1;
    for (int i = 0; i < len; i++)
        if (text[i] == '\n')
            n++;
    return n;
}

static int line_start(int line) {              /* line 번째 줄(0부터)의 시작 인덱스 */
    int i = 0;
    while (line > 0 && i < len)
        if (text[i++] == '\n')
            line--;
    return i;
}

static int line_len(int start) {
    int e = start;
    while (e < len && text[e] != '\n')
        e++;
    return e - start;
}

static void locate(int *line, int *col) {      /* 커서가 몇 번째 줄, 몇 번째 칸인지 */
    int l = 0, s = 0;
    for (int i = 0; i < cur; i++)
        if (text[i] == '\n') {
            l++;
            s = i + 1;
        }
    *line = l;
    *col = cur - s;
}

static void insert_char(char c) {
    if (len >= MAXTEXT) {
        set_msg("File too large (8192 bytes max)");
        return;
    }
    for (int i = len; i > cur; i--)
        text[i] = text[i - 1];
    text[cur++] = c;
    len++;
    modified = 1;
}

static void delete_at(int pos) {
    for (int i = pos; i < len - 1; i++)
        text[i] = text[i + 1];
    len--;
    modified = 1;
}

static void move_vert(int delta) {
    int cl, cc;
    locate(&cl, &cc);
    int target = cl + delta;
    if (target < 0)
        target = 0;
    if (target >= nlines())
        target = nlines() - 1;
    int s = line_start(target);
    int ll = line_len(s);
    cur = s + (cc < ll ? cc : ll);
}

/* ---------------- 화면 ---------------- */

static char glyph(char c) {
    if (c == '\t')
        return ' ';
    return (c < 32 || c > 126) ? '?' : c;
}

static void draw(void) {
    int cl, cc;
    locate(&cl, &cc);
    if (cl < top)
        top = cl;
    if (cl >= top + TEXT_ROWS)
        top = cl - TEXT_ROWS + 1;
    if (cc < left)
        left = cc;
    if (cc >= left + SCR_W)
        left = cc - SCR_W + 1;

    char row[SCR_W];
    int idx = line_start(top), more = 1;
    for (int r = 0; r < TEXT_ROWS; r++) {
        memset(row, ' ', SCR_W);
        if (more) {
            int i = idx, col = 0;
            while (i < len && text[i] != '\n') {
                if (col >= left && col < left + SCR_W)
                    row[col - left] = glyph(text[i]);
                col++;
                i++;
            }
            if (i < len)
                idx = i + 1;
            else
                more = 0;
        }
        putat(0, 1 + r, row, SCR_W, 0x07);
    }

    char bar[SCR_W];
    memset(bar, ' ', SCR_W);
    int p = 0;
    if (msg[0]) {
        p = put(bar, p, " ");
        put(bar, p, msg);
    } else {
        p = put(bar, p, " ^S save  ^X exit | ");
        p = put(bar, p, path);
        p = put(bar, p, " | Ln ");
        p = put_dec(bar, p, cl + 1);
        p = put(bar, p, ", Col ");
        p = put_dec(bar, p, cc + 1);
        if (modified)
            put(bar, p, " | modified");
    }
    putat(0, STATUS_Y, bar, SCR_W, 0x70);
    gotoxy(cc - left, 1 + cl - top);
}

/* ---------------- 저장 / 종료 ---------------- */

static int save(void) {
    int rc = file_write(path, text, (uint32_t)len);
    if (rc < 0) {
        set_msg_num("Save failed (error ", rc, ")");
        return -1;
    }
    modified = 0;
    set_msg_num("Saved ", len, " bytes");
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        eprintf("usage: edit <file>\n");
        return 1;
    }
    if (!isatty(0) || !isatty(1)) {
        eprintf("edit: needs the keyboard and screen (cannot be used with | or redirection)\n");
        return 1;
    }
    if (strlen(argv[1]) >= PATH_MAX) {
        eprintf("edit: path too long\n");
        return 1;
    }
    memcpy(path, argv[1], strlen(argv[1]) + 1);

    int n = file_read(path, text, MAXTEXT);
    if (n >= 0) {
        len = n;
    } else if (n == -2) {                         /* 없는 파일: 새로 만든다 */
        set_msg("New file");
    } else {
        eprintf("edit: cannot open '%s' (error %d)\n", path, n);
        return 1;
    }

    clear_screen();
    for (;;) {
        draw();
        int c = getchar();
        if (c < 0)
            break;                                /* Ctrl+C 등으로 중단 */
        msg[0] = 0;
        switch (c) {
        case KEY_UP:    move_vert(-1); break;
        case KEY_DOWN:  move_vert(1); break;
        case KEY_PGUP:  move_vert(-(TEXT_ROWS - 1)); break;
        case KEY_PGDN:  move_vert(TEXT_ROWS - 1); break;
        case KEY_LEFT:  if (cur > 0) cur--; break;
        case KEY_RIGHT: if (cur < len) cur++; break;
        case KEY_HOME:  { int cl, cc; locate(&cl, &cc); cur -= cc; break; }
        case KEY_END:   { int cl, cc; locate(&cl, &cc); cur += line_len(cur - cc) - cc; break; }
        case KEY_DEL:   if (cur < len) delete_at(cur); break;
        case '\b':      if (cur > 0) { delete_at(cur - 1); cur--; } break;
        case '\n':      insert_char('\n'); break;
        case '\t':      for (int i = 0; i < 4; i++) insert_char(' '); break;
        case 0x13:      save(); break;            /* Ctrl+S */
        case 0x18:                                /* Ctrl+X */
            if (!modified)
                goto done;
            set_msg("Save changes? (y = save, n = discard, other = cancel)");
            draw();
            c = getchar();
            if (c == 'y' || c == 'Y') {
                if (save() == 0)
                    goto done;
            } else if (c == 'n' || c == 'N') {
                goto done;
            } else {
                set_msg("Cancelled");
            }
            break;
        default:
            if (c >= 32 && c < 127)
                insert_char((char)c);
            break;
        }
    }
done:
    clear_screen();
    return 0;
}
