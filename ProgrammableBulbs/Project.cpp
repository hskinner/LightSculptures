#include "Room.h"
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <new>

namespace room {
namespace {
// A bounded, schema-directed reader. No JSON tree or recursion on user input.
// Values are consumed directly into a candidate Project, in any member order.
class Reader {
  const char *p;
  const char *end;
  const char *error = nullptr;

  bool fail(const char *why) {
    if (!error) error = why;
    return false;
  }
  char peek() const { return p == end ? 0 : *p; }
  void space() { while (peek()==' ' || peek()=='\n' || peek()=='\r' || peek()=='\t') ++p; }
  bool take(char c) {
    if (peek()!=c) return false;
    ++p;
    return true;
  }
  static int hex(char c) {
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    return -1;
  }
  int unicode() {
    int code = 0;
    for (int i=0; i<4; ++i) {
      int n = hex(peek());
      if (n < 0) return -1;
      ++p;
      code = code*16+n;
    }
    return code;
  }
  template<size_t N> bool text(char (&dst)[N]) {
    if (!take('"')) return fail("Expected a string.");
    size_t size = 0;
    while (!take('"')) {
      unsigned c = (unsigned char)peek();
      if (c < 32) return fail("Invalid JSON string.");
      ++p;
      if (c == '\\') {
        if (take('u')) {
          int cp = unicode();
          if (cp >= 0xd800 && cp <= 0xdbff) {
            if (!take('\\') || !take('u')) return fail("Missing Unicode surrogate.");
            int low = unicode();
            if (low < 0xdc00 || low > 0xdfff) return fail("Bad Unicode surrogate.");
            cp = 65536 + (cp-0xd800)*1024 + low-0xdc00;
          }
          if (cp <= 0 || (cp >= 0xdc00 && cp <= 0xdfff)) return fail("Invalid Unicode escape.");
          c = cp;
        } else {
          const char escapes[] = "\"\\/bfnrt";
          const char *at = peek() ? strchr(escapes, peek()) : nullptr;
          if (!at) return fail("Invalid JSON escape.");
          c = "\"\\/\b\f\n\r\t"[at-escapes];
          ++p;
        }
      } else if (c >= 128) {
        if (c < 194 || c > 244) return fail("Invalid UTF-8.");
        int more = c < 224 ? 1 : c < 240 ? 2 : 3;
        c &= 0x7f >> (more+1);
        for (int j=0; j<more; ++j) {
          if ((peek() & 192) != 128) return fail("Invalid UTF-8.");
          c = c*64 + (*p++ & 63);
        }
        if ((more==2 && c<2048) || (more==3 && c<65536) || c>0x10ffff ||
            (c>=0xd800 && c<=0xdfff)) return fail("Invalid UTF-8.");
      }
      size_t bytes = c<128 ? 1 : c<2048 ? 2 : c<65536 ? 3 : 4;
      if (size+bytes >= N) return fail("String is too long.");
      for (size_t j=bytes-1; j>0; --j) {
        dst[size+j] = char(128 | (c & 63));
        c >>= 6;
      }
      dst[size] = char((bytes==1 ? 0 : bytes==2 ? 192 : bytes==3 ? 224 : 240) | c);
      size += bytes;
    }
    dst[size] = 0;
    return true;
  }
  bool boolean(bool &b) {
    if (end-p>=4 && !memcmp(p,"true",4)) { b=true; p+=4; return true; }
    if (end-p>=5 && !memcmp(p,"false",5)) { b=false; p+=5; return true; }
    return fail("Expected true or false.");
  }
  bool digit() const { return peek()>='0' && peek()<='9'; }
  template<class T> bool number(T &v, uint32_t lo, uint32_t hi) {
    if (!digit()) return fail("Expected a nonnegative integer.");
    uint64_t n = 0;
    if (!take('0')) while (digit()) {
      n = n*10 + (*p++ - '0');
      if (n > hi) return fail("Integer exceeds its maximum.");
    }
    if (n < lo) return fail("Integer below its minimum.");
    v = T(n);
    return true;
  }
  bool coordinate() {
    const char *start = p;
    take('-');
    if (!digit()) return false;
    if (!take('0')) while (digit()) ++p;
    if (take('.')) {
      if (!digit()) return false;
      while (digit()) ++p;
    }
    if (take('e') || take('E')) {
      if (!take('-')) take('+');
      if (!digit()) return false;
      while (digit()) ++p;
    }
    char buf[64];
    if (size_t(p-start) >= sizeof(buf)) return false;
    memcpy(buf, start, p-start);
    buf[p-start] = 0;
    double n = strtod(buf, nullptr);
    return n>=0 && n<=1;
  }
  template<typename F> bool list(char open, char close, F item) {
    if (!take(open)) return fail("Expected an object or array.");
    space();
    if (take(close)) return true;
    do {
      space();
      if (!item()) return fail("Invalid project value.");
      space();
    } while (take(','));
    return take(close) || fail("Missing comma or closing bracket.");
  }
  template<size_t N, typename F> bool object(const char *const (&keys)[N], F read) {
    static_assert(N<=32, "Member bitset too small");
    uint32_t seen = 0;
    return list('{','}',[&] {
      char key[24];
      if (!text(key)) return false;
      space();
      if (!take(':')) return fail("Missing colon after property.");
      space();
      for (size_t i=0; i<N; ++i) {
        if (strcmp(keys[i],key)) continue;
        if (seen & (1U<<i)) return fail("Duplicate project property.");
        seen |= 1U<<i;
        return read(i);
      }
      return fail("Unknown project property.");
    });
  }
  bool palette(RGB *colors, int &count) {
    count = 0;
    return list('[',']',[&] {
      if (count>=MaxColors) return fail("Maximum 32 colors per palette.");
      char s[8];
      if (!text(s) || strlen(s)!=7 || s[0]!='#') return fail("Expected #RRGGBB.");
      int rgb = 0;
      for (int i=1; i<7; ++i) {
        int n = hex(s[i]);
        if (n<0) return fail("Expected #RRGGBB.");
        rgb = rgb*16+n;
      }
      colors[count++] = {uint8_t(rgb>>16),uint8_t(rgb>>8),uint8_t(rgb)};
      return true;
    }) && (count || fail("Empty palette."));
  }
  bool choice(bool &out, const char *a, const char *b) {
    char s[16];
    if (!text(s)) return false;
    out = !strcmp(s,a);
    return out || !strcmp(s,b) || fail("Unknown effect mode.");
  }
  bool group(Group &g) {
    static const char *const keys[] = {
      "name","colors","cycle","transition_ms","curve","pulse","pulse_ms","minimum",
      "maximum","wave","flashes","flash_colors","min_gap_ms","max_gap_ms","flash_ms",
      "flash_level","flash_shape","timing","delay_ms","pre_roll","seed"
    };
    if (!object(keys,[&](int id) {
      switch (id) {
        case 0: return text(g.name);
        case 1: return palette(g.colors,g.count);
        case 2: return boolean(g.cycle);
        case 3: return number(g.transitionMs,500,300000);
        case 4: return choice(g.smooth,"Smooth","Linear");
        case 5: return boolean(g.pulse);
        case 6: return number(g.pulseMs,500,300000);
        case 7: return number(g.minimum,0,100);
        case 8: return number(g.maximum,0,100);
        case 9: return choice(g.sine,"Sine","Linear");
        case 10: return boolean(g.flashes);
        case 11: return palette(g.flashColors,g.flashCount);
        case 12: return number(g.minGap,10,3600000);
        case 13: return number(g.maxGap,10,3600000);
        case 14: return number(g.flashMs,10,300000);
        case 15: return number(g.flashLevel,0,100);
        case 16: return choice(g.fade,"Fade","Instant");
        case 17: {
          const char *modes[] = {"Synchronized","Staggered","Random","Individual"};
          char s[16];
          if (!text(s)) return false;
          for (int i=0; i<4; ++i)
            if (!strcmp(s,modes[i])) { g.timing = Timing(i); return true; }
          return fail("Unknown timing mode.");
        }
        case 18: return number(g.delayMs,0,3600000);
        case 19: return boolean(g.preRoll);
        default: return number(g.seed,0,UINT32_MAX);
      }
    })) return false;
    int chars = 0;
    for (unsigned char c : g.name) {
      if (!c) break;
      if ((c&192)!=128) ++chars;
    }
    char *name = g.name;
    while (isspace((unsigned char)*name)) ++name;
    size_t n = strlen(name);
    while (n && isspace((unsigned char)name[n-1])) --n;
    if (!n || chars>48) return fail("Group names must be 1 to 48 characters.");
    memmove(g.name,name,n);
    g.name[n] = 0;
    return (g.minimum<=g.maximum && g.minGap<=g.maxGap) || fail("Minimum exceeds maximum.");
  }
 public:
  Reader(const char *s, size_t n) : p(s), end(s+n) {}
  const char *read(Project &r) {
    static const char *const keys[] = {"version","layout","brightness","groups","bulbs"};
    space();
    bool ok = object(keys,[&](int id) {
      if (id==0) {
        int version;
        return number(version,1,1);
      }
      if (id==1) {
        char layout[8];
        return text(layout) && (!strcmp(layout,"Row") || !strcmp(layout,"Grid") ||
               !strcmp(layout,"Free") || fail("Unknown layout."));
      }
      if (id==2) return number(r.brightness,0,100);
      if (id==3) return list('[',']',[&] {
        if (r.groupCount>=MaxGroups) return fail("Maximum 16 groups.");
        Group &g = r.groups[r.groupCount];
        if (!group(g)) return false;
        for (int i=0; i<r.groupCount; ++i)
          if (!strcasecmp(g.name,r.groups[i].name)) return fail("Duplicate group name.");
        ++r.groupCount;
        return true;
      });
      return list('[',']',[&] {
        if (r.bulbCount>=MaxBulbs) return fail("Maximum 64 virtual bulbs.");
        Bulb &b = r.bulbs[r.bulbCount++];
        static const char *const fields[] = {"group","delay_ms","x","y"};
        return object(fields,[&](int field) {
          if (field==0) return number(b.group,0,MaxGroups-1);
          if (field==1) return number(b.start,0,3600000);
          return coordinate() || fail("Coordinates must be between 0 and 1.");
        });
      });
    });
    if (!ok) return error;
    space();
    if (p!=end) return "Unexpected data after project.";
    if (!r.bulbCount || !r.groupCount) return "Include groups and bulbs.";
    for (int i=0; i<r.bulbCount; ++i)
      if (r.bulbs[i].group>=r.groupCount) return "Bulb refers to a missing group.";
    r.schedule();
    return nullptr;
  }
};
}  // namespace

const char *parse(Project &out, const char *json, size_t length) {
  if (!json || !length || length>MaxBytes) return "Expected 1 to 32768 bytes.";
  new (&out) Project();  // reset in place, never put a Project on a task stack
  return Reader(json,length).read(out);
}
}  // namespace room
