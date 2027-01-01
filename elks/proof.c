/* Paper preview. Paint directly into display memory or keep just 23 terminal
 * rows. No framebuffer in the ELKS data segment and no page-sized bitmap. */
/* Keep this cold code with the far tables to
   leave room for the editor in three code blocks. See calls.py. */
#pragma code_seg("EP_PREVIEW", "FAR_DATA")
#include "proof.h"
#include "commands.h"
#include "screen_cga.h"
#include "print_strokes.h"
#include "printer.h"
#include "store.h"
#include "picture_image.h"
#include "paths.h"
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>

enum { WIDTH = 640, ROWS = PREVIEW_ROWS };
#define HEIGHT (planar_pitch ? 23*planar_pitch : 184)
#define VERTICAL_SCALE (planar_pitch == 19 ? 720 : planar_pitch ? 823 : 1440)
typedef volatile unsigned char __far *Video;
static int scale, left, upper, right_edge, bottom;
/* The graphics viewport is below the title bar. */
static Video scan(int y) {
    if (planar_pitch) return (Video)0xa0000000UL + (y+planar_top+planar_pitch)*80u;
    return (Video)0xb8000000UL + ((y & 1) ? 8192 : 0) + (y/2+4)*80;
}

/* Clip strokes and glyphs to the paper and leave the bars alone. */
static void dot(int x, int y) {
    if (x >= left && x < right_edge && y >= upper && y < bottom &&
        (unsigned)x < WIDTH && (unsigned)y < HEIGHT)
        scan(y)[x>>3] &= ~(128u >> (x&7));
}

/* Twips to pixels. CGA scanlines are twice as tall as their pixels are wide. */
static int across(long x) { return left + (int)((x*scale + 360)/720); }
static int down(long y) { return upper + (int)((y*scale + VERTICAL_SCALE/2)/VERTICAL_SCALE); }

static const uint8_t dots[] = {0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};

typedef struct {
    char *document;
    PictureImage *image;
    char name[15];
} Pictures;

/* Reuse the decoder for successive scanlines of a linked picture. */
static PictureImage *picture(Pictures *pictures, const char *name) {
    if (strcmp(pictures->name,name)) {
        char path[260];
        picture_image_close(pictures->image);
        strcpy(pictures->name,name);
        pictures->image = linked_picture(pictures->document,name,path,sizeof path) ?
                          picture_image_open(path) : NULL;
    }
    return pictures->image;
}

/* Draw into a clipped display band. Step along the source row with integers
   instead of doing a 32-bit division for every dot on an 8086. */
static void raster(PictureImage *image, int start, int end, long above, long below,
                   int first, int last, int clip_left, int clip_right) {
    int y, w, h, width, skip, step;
    if (!image || end <= start || below <= above) return;
    w = picture_image_width(image);
    h = picture_image_height(image);
    width = end-start;
    skip = w/width;
    step = w%width;
    if (clip_left < start) clip_left = start;
    if (clip_right > end) clip_right = end;
    if (clip_left >= clip_right) return;
    for (y=first; y<last; ++y) {
        const uint32_t *line = picture_image_row(image,(int)((y-above)*h/(below-above)));
        Video v = scan(y);
        long initial = (long)(clip_left-start)*w;
        int source = initial/width, x;
        unsigned fraction = initial%width;
        if (!line) return;
        for (x=clip_left; x<clip_right; ++x) {
            uint32_t rgb = line[source];
            unsigned gray = ((rgb >> 16)*5 + ((rgb >> 8)&255)*9 + (rgb&255)*2) >> 4;
            unsigned bit = 128u >> (x&7);
            if (gray > 8+16u*dots[(y&3)*4+(x&3)]) v[x>>3] |= bit;
            else v[x>>3] &= ~bit;
            source += skip;
            fraction += step;
            if (fraction >= (unsigned)width) { ++source; fraction -= width; }
        }
    }
}

/* Paint only the portion of this picture in the current band of the page.
   Keep one decoder open while the page engine sends successive bands. */
static void draw_picture(void *context, const PrintPicture *part) {
    Pictures *pictures = context;
    int start = across(part->left), end = across(part->left+part->width);
    long top = part->top - (long)part->part*PRINT_ROW;
    int above = down(top), below = down(top+(long)part->parts*PRINT_ROW);
    int first = down(part->top), last = down(part->top+PRINT_ROW);
    if (first < 0) first = 0;
    if (last > HEIGHT) last = HEIGHT;
    if (first >= last || end <= 0 || start >= WIDTH || start >= end ||
        below <= above || strlen(part->name) >= sizeof pictures->name) return;
    raster(picture(pictures,part->name),start,end,above,below,first,last,left,right_edge);
}

/* Rasterise only visible picture rows, after the editable cells have been
   painted. Missing files and memory pressure leave the labelled frame. */
int layout_pictures(Sheets *book, const Sheet *page, int first, int body_top, int last_row, int origin, char *path) {
    Pictures pictures = {NULL,NULL,""};
    int painted = 0;
    size_t i;
    int pitch = planar_pitch ? planar_pitch : 10;
    paper_ink();
    pictures.document = path;
    for (i=0; i<page->count; ++i) {
        const SheetPiece *part = page->pieces+i;
        int y = part->row-first, x, top;
        TextLine line;
        PictureLink link;
        char name[15];
        unsigned j;
        PictureImage *image;
        long above;
        if (part->kind != ROW_PICTURE || y < 0 || y > last_row-body_top || (part->flags & PIECE_IS_SOURCE)) continue;
        line = piece_line(book,page,part);
        if (!picture_link(&layout,line.start,&link) || !link.name_length || link.name_length >= sizeof name) continue;
        for (j=0; j<link.name_length; ++j) name[j] = text_byte(&layout.text,link.name+j);
        name[j] = 0;
        image = picture(&pictures,name);
        if (!image) continue;
        x = (origin+part->left+line.left_edge+line.moved)*8;
        top = (planar_pitch ? 2*pitch : 16)+pitch*(y+body_top-3);
        above = top-(long)pitch*part->part;
        raster(image,x,x+8*line.picture_width,above,above+(long)pitch*line.picture_rows,
               top < 8 ? 8 : top,top+pitch > HEIGHT-8 && !planar_pitch ? HEIGHT-8 : top+pitch,
               8,(COLS-1)*8);
        painted = 1;
    }
    picture_image_close(pictures.image);
    return painted;
}

/* Black or halftone filled area. Thin lines always get a pixel. */
static void block(int x, int y, int r, int b, unsigned shade) {
    int i;
    if (r <= x) r = x+1;
    if (b <= y) b = y+1;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (r > WIDTH) r = WIDTH;
    if (b > HEIGHT) b = HEIGHT;
    for (; y < b; ++y)
        for (i=x; i<r; ++i) if (shade >= 100 || dots[(y&3)*4+(i&3)]*6 < shade) dot(i,y);
}

/* Reuse the PDF engine's border joins. */
static void rule(void *unused, int32_t x, int32_t y, int32_t r, int32_t b) {
    (void)unused;
    block(across(x),down(y),across(r),down(b),100);
}

/* Paint paragraph shading before its text. */
static void shade(void *unused, const PrintShade *s) {
    (void)unused;
    block(across(s->left),down(s->top),across(s->left+s->width),down(s->top+s->height),s->percent);
}

/* At fit-width a 12 point letter has about six scanlines, including
   leading. Three dots by five reads better here than dropping two rows
   from the Draft alphabet. Rows are given in octal, top to bottom. */
static unsigned small_shape(int c) {
    static const uint16_t digits[] = {
        075557,026227,071747,071717,055711,074717,074757,071222,075757,075717
    };
    static const uint16_t capitals[] = {
        025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,
        055655,044447,057755,057775,025552,065644,025573,065655,034217,072222,
        055557,055552,055775,055255,055222,071247
    };
    static const uint16_t lower[] = {
        003135,044656,003443,011353,002563,012722,003531,044655,020222,010152,
        045655,062223,005775,006555,002552,006564,003531,003444,003217,027223,
        005557,005552,005775,005255,005531,007247
    };
    if (c >= 'a' && c <= 'z') return lower[c-'a'];
    if (c >= 'A' && c <= 'Z') return capitals[c-'A'];
    if (c >= '0' && c <= '9') return digits[c-'0'];
    switch (c) {
    case '.': return 000002;
    case ',': return 000024;
    case ':': return 002020;
    case ';': return 002024;
    case '!': return 022202;
    case '?': return 061202;
    case '-': return 000700;
    case '_': return 000007;
    case 39: return 022000;
    case '"': return 055000;
    case '/': return 011244;
    case '(': return 012221;
    case ')': return 042224;
    case '+': return 002720;
    case '=': return 007070;
    default: return 0;
    }
}

/* Keep each stem visible even if a proportional letter is narrower than
   the grid. The font column of an i or punctuation may be the only one. */
static void glyph(unsigned letter, int x, int y, int w, int h, const PrintLook *look) {
    const uint8_t __far *shape;
    int i, j, source_rows, columns;
    unsigned small;
    if (letter == ' ' || letter == 160 || x+w < 0 || x >= WIDTH || y < 0 || y-h >= HEIGHT) return;
    shape = cga_shape(letter);
    if (w > 1) --w;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (h <= 2) {
        if (letter != '.' && letter != ',') block(x,y-h,x+w,y,100);
        return;
    }
    small = h < 7 ? small_shape(letter) : 0;
    source_rows = small ? 5 : 7;
    columns = small ? 3 : 5;
    if (small && h == 4 && scale >= 34) h = 5;
    for (i=0; i<h; ++i) {
        int source = (i*source_rows+source_rows/2)/h;
        unsigned bits = small ? (small >> (12-3*source)) & 7 : shape[source];
        int offset = look->italic ? (h-i)/3 : 0;
        if (!bits) continue;
        if (w < columns) {
            for (j=0; j<columns; ++j) if (bits & (1 << (columns-1-j)))
                dot(x+j*w/columns+offset,y-h+i);
        } else {
            for (j=0; j<w; ++j) {
                int col = (j*columns+columns/2)/w;
                if (bits & (1 << (columns-1-col))) {
                    dot(x+j+offset,y-h+i);
                    if (look->bold && w >= 5) dot(x+j+offset+1,y-h+i);
                }
            }
        }
    }
}

/* Each run shares a baseline and a typeface. Measure advances before
   rounding screen coordinates so that rounding errors do not accumulate. */
static void graphics_run(void *unused, const PrintRun *run) {
    const PrintLook *look = &run->look;
    int i, y = down(run->top + 185 - look->baseline*10L);
    int h = (int)((look->half_points*7L*scale+VERTICAL_SCALE/2)/VERTICAL_SCALE);
    long x = run->left;
    int l = across(x), r = l;
    (void)unused;
    if (run->advance && run->count && is_stroke(run->letters[0])) {
        const StrokePlace identity = {0,0,1,1};
        strokes_paint(run,&identity,rule,NULL);
        return;
    }
    if (y < -3 || y-h >= HEIGHT) return;
    for (i=0; i<run->count; ++i) {
        int start = r;
        x += run->advance ? run->advance : printer_letter_width(look->font,look->bold,
                                        look->italic,look->half_points,run->letters[i]);
        r = across(x);
        glyph(run->letters[i],start,y,r-start,h,look);
    }
    if (look->underlines) {
        int u = h < 7 ? y : y+1;
        block(l,u,r,u+1,100);
    }
    if (look->underlines > 1) block(l,y+3,r,y+4,100);
    if (look->strike) block(l,y-h/2,r,y-h/2+1,100);
}

/* A white page against a stippled background. Set whole bytes wherever
   possible, so page turns cost roughly one screenful of writes. */
static void paper_background(void) {
    int x,y;
    for (y=0; y<HEIGHT; ++y) {
        Video v = scan(y);
        for (x=0; x<WIDTH; x+=8) {
            unsigned bits = (y&1) ? 0x22 : 0x88;
            if (y >= upper && y < bottom && x+8 > left && x < right_edge) {
                unsigned mask = 255;
                if (x < left) mask >>= left-x;
                if (x+8 > right_edge) mask &= 255u << (x+8-right_edge);
                bits |= mask;
            }
            *v++ = bits;
        }
    }
}

/* A text terminal uses the built-in typewriter's line and column rules. */
static void text_run_on_page(void *file, const PrintRun *run) {
    int x = (int)((run->left+72)/144)+left, y = (int)((run->top+120)/240)+upper;
    int i;
    char *row;
    if ((unsigned)y >= (file ? BAND : ROWS)) return;
    row = file ? cells.file[y] : cells.view[y];
    for (i=0; i<run->count; ++i,++x) if ((unsigned)x < (file ? CARRIAGE : COLS)) {
        unsigned ch = run->letters[i];
        if (ch == 0x2500 || ch == 0x2501 || ch == 0x2550) ch = '-';
        else if (ch == 0x2502 || ch == 0x2503 || ch == 0x2551) ch = '|';
        else if (is_stroke(ch)) ch = '+';
        row[x] = ch >= 32 && ch < 127 ? ch : '?';
    }
}

/* Paginated plain text. Share the terminal's typewriter and buffer.
   Blank rows after the last printed line are covered by the form feed. */
static int put_sheet(PrintPages *pages, unsigned page, int fd, int rows, int crlf) {
    int first, i, pending = 0;
    PrintOutput output;
    memset(&output,0,sizeof output);
    output.context = &fd;
    output.run = text_run_on_page;
    left = 0;
    for (first=0; first<rows; first+=BAND) {
        upper = -first;
        output.from = (long)first*PRINT_ROW;
        output.until = output.from + BAND*PRINT_ROW;
        memset(&cells,' ',sizeof cells);
        if (!print_page(pages,page,&output) || store_failed() || format_damage()) return 0;
        for (i=0; i<BAND && first+i<rows; ++i) {
            char line[CARRIAGE+2];
            memcpy(line,cells.file[i],CARRIAGE);
            int n = CARRIAGE;
            while (n && line[n-1]==' ') --n;
            if (!n) { ++pending; continue; }
            while (pending) {
                if (write(fd,crlf ? "\r\n" : "\n",1+crlf) != 1+crlf) return 0;
                --pending;
            }
            if (crlf) line[n++] = '\r';
            line[n++] = '\n';
            if (write(fd,line,n) != n) return 0;
        }
    }
    return write(fd,"\f",1) == 1;
}

/* Devices are explicitly chosen and confirmed. Never create or unlink one. */
const char *plain_print(PrintPages *pages, const char *path, int device) {
    int fd = device ? open(path,O_WRONLY|O_NOCTTY|O_EXCL) : open(path,O_WRONLY|O_CREAT|O_EXCL,0666);
    int32_t width, height;
    unsigned page = 0;
    int failed = 0, aborted = 0, crlf = 1;
    struct termios tty;
    if (fd < 0) return device ? "Cannot open printer port." : "Cannot create print file.";
    /* A cooked serial line already inserts CR before each LF. */
    if (device && !tcgetattr(fd,&tty) && (tty.c_oflag & OPOST) && (tty.c_oflag & ONLCR))
        crlf = 0;
    while (print_paper(pages,page,&width,&height)) {
        if (stopped || (interactive && cancelled())) { aborted = failed = 1; break; }
        if (width <= 0 || width > (long)CARRIAGE*PRINT_CELL || height <= 0 || height > 65535L ||
            !put_sheet(pages,page,fd,(int)((height+PRINT_ROW-1)/PRINT_ROW),crlf) || page == 65534u) {
            failed = 1;
            break;
        }
        ++page;
    }
    if (close(fd) || !page || print_failed(pages) || store_failed() || format_damage()) failed = 1;
    if (device) return failed ? "Print interrupted. Check the printer before trying again." : NULL;
    if (failed) unlink(path);
    sync();
    if (aborted) return "Cancelled.";
    return failed ? "Cannot finish print file. Check paper size, memory and disk space." : NULL;
}

/* Emit a complete short string. */
static void terminal(const char *s) {
    size_t n = strlen(s);
    while (n) {
        int done = write(1,s,n);
        if (done <= 0) { stopped = 1; break; }
        s += done;
        n -= done;
    }
}

/* Page number and controls stay in view while panning. */
static void bars(PrintPages *pages, unsigned page, int graphics, int zoom) {
    char caption[80] = "  Electric Platen    Print Preview    Page ";
    const char *hint = graphics ? " PgUp/Dn Page   W Width   +/- Zoom   Arrows Pan   Home First  End Last  Esc Back" :
                                  "  PgUp/PgDn Page     Arrows Pan     Home First     End Last     Esc Back";
    static const char *const levels[] = {"Fit page","Fit width","Read","Detail"};
    int x,y;
    decimal(caption+strlen(caption),page+1);
    strcat(caption," of ");
    decimal(caption+strlen(caption),print_known(pages));
    if (!print_all_known(pages)) strcat(caption,"+");
    if (graphics) {
        strcat(caption,"       ");
        strcat(caption,levels[zoom]);
        for (x=0; x<80; ++x) {
            cga_draw(x,0,x<(int)strlen(caption) ? caption[x] : ' ',BAR);
            cga_draw(x,planar_pitch ? 24 : 20,x<(int)strlen(hint) ? hint[x] : ' ',BAR);
        }
    } else {
        terminal("\033[H\033[0;30;47m");
        terminal(caption);
        terminal("\033[K\033[0;37;44m");
        for (y=0; y<ROWS; ++y) {
            char line[COLS];
            memcpy(line,cells.view[y],COLS);
            terminal("\r\n");
            if (write(1,line,COLS) != COLS) stopped = 1;
        }
        terminal("\r\n\033[0;30;47m");
        terminal(hint);
        terminal("\033[K");
    }
}

/* Clamp panning to the visible page, centring small sheets. */
static int origin(int offset, int paper_size, int visible) {
    if (paper_size < visible) return (visible-paper_size)/2;
    if (offset > 0) return 0;
    if (offset < visible-paper_size) return visible-paper_size;
    return offset;
}

/* Draw just the requested page. At a page boundary an extra turn stays
   on the current page instead of dropping back to the editor. */
const char *preview(PrintPages *pages, int graphics, char *path) {
    Pictures pictures = {NULL,NULL,""};
    unsigned page = 0, next = 0;
    int zoom = 0;
    PrintOutput output;
    pictures.document = path;
    memset(&output,0,sizeof output);
    output.run = graphics ? graphics_run : text_run_on_page;
    output.context = &pictures;
    if (graphics) { output.shade = shade; output.picture = draw_picture; }
    while (!stopped) {
        int k, w, h;
        int32_t width, height;
        if (!print_paper(pages,next,&width,&height)) {
            if (!next || print_failed(pages)) return "Cannot lay out page.";
            next = page;
            continue;
        }
        if (page != next) left = upper = 0;
        page = next;
        if (width <= 0 || height <= 0) return "Invalid paper size.";
        if (graphics) {
            int fit = (int)((HEIGHT-4L)*VERTICAL_SCALE/height);
            scale = (int)((WIDTH-8)*720L/width);
            if (!zoom && fit < scale) scale = fit;
            if (zoom >= 2) scale = zoom == 2 ? 60 : 96;
            if (scale < 1) scale = 1;
            if (scale > 144) scale = 144;
            w = (int)(width*scale/720);
            h = (int)(height*scale/VERTICAL_SCALE);
            left = origin(left,w,WIDTH);
            upper = origin(upper,h,HEIGHT);
            right_edge = left+w;
            bottom = upper+h;
            paper_ink();
            paper_background();
        } else {
            left = origin(left,(int)((width+143)/144),COLS);
            upper = origin(upper,(int)((height+239)/240),ROWS);
            memset(&cells,' ',sizeof cells);
        }
        k = print_page(pages,page,&output);
        picture_image_close(pictures.image);
        pictures.image = NULL;
        *pictures.name = 0;
        if (!k || store_failed() || format_damage())
            return "Error reading page.";
        bars(pages,page,graphics,zoom);
        k = key();
        switch (k) {
        case 27: case 'q': case CTRL('Q'): case 13: return NULL;
        case NEXT: case ' ': case 'n': if (page < 65534u) ++next; break;
        case PRIOR: case 'p': if (page) --next; break;
        case HOME: next = 0; left = upper = 0; break;
        case END:
            while (!print_all_known(pages) && !print_failed(pages)) {
                if (cancelled()) break;
                print_count_on(pages);
                if (!(print_known(pages) % 8)) bars(pages,page,graphics,zoom);
            }
            if (print_all_known(pages) && print_known(pages)) next = print_known(pages)-1;
            break;
        case UP: upper += graphics ? 64 : 10; break;
        case DOWN: upper -= graphics ? 64 : 10; break;
        case LEFT: left += graphics ? 160 : 16; break;
        case RIGHT: left -= graphics ? 160 : 16; break;
        case 'w': case 'W': if (graphics) { zoom = !zoom; left = upper = 0; } break;
        case '+': case '=': if (graphics && zoom < 3) { ++zoom; left = upper = 0; } break;
        case '-': if (graphics && zoom) { --zoom; left = upper = 0; } break;
        }
    }
    return NULL;
}
