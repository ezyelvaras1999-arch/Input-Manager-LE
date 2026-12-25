#include "../core/AutoOpen.h"
#include <cstdio>
using imcore::AutoOpen;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)
int main() {
    {   // opens after the debounce, closes when the field is left
        AutoOpen a; bool open = false;
        CHECK(a.Update(0.0, false, open, 2, false) == AutoOpen::kNone);
        CHECK(a.Update(1.00, true, open, 2, false) == AutoOpen::kNone);     // just risen
        CHECK(a.Update(1.20, true, open, 2, false) == AutoOpen::kOpen);
        open = true;
        CHECK(a.Update(1.30, true, open, 2, false) == AutoOpen::kNone);
        CHECK(a.Update(5.00, false, open, 2, false) == AutoOpen::kClose);
        open = false;
        CHECK(a.Update(5.10, false, open, 2, false) == AutoOpen::kNone);
    }
    {   // a flicker shorter than the debounce does nothing
        AutoOpen a;
        a.Update(1.00, true, false, 2, false);
        CHECK(a.Update(1.05, false, false, 2, false) == AutoOpen::kNone);
        CHECK(a.Update(2.00, false, false, 2, false) == AutoOpen::kNone);
    }
    {   // closed by the player while the field is still focused: it does not come back until the field is left
        AutoOpen a; bool open = false;
        a.Update(1.0, true, open, 2, false);
        CHECK(a.Update(1.2, true, open, 2, false) == AutoOpen::kOpen); open = true;
        a.Update(2.0, true, open, 2, false);
        open = false;                                                      // player pressed Back
        CHECK(a.Update(3.0, true, open, 2, false) == AutoOpen::kNone);
        CHECK(a.Update(9.0, true, open, 2, false) == AutoOpen::kNone);
        a.Update(10.0, false, open, 2, false);                             // left the field
        a.Update(11.0, true, open, 2, false);
        CHECK(a.Update(11.3, true, open, 2, false) == AutoOpen::kOpen);    // a new field: opens again
    }
    {   // opened by hand: not closed by the game's flag
        AutoOpen a;
        a.Update(1.0, true, true, 2, false);
        CHECK(a.Update(5.0, false, true, 2, false) == AutoOpen::kNone);
    }
    {   // mode 1: only with the gamepad; mode 0: never
        AutoOpen a;
        a.Update(1.0, true, false, 1, false);
        CHECK(a.Update(1.3, true, false, 1, false) == AutoOpen::kNone);
        CHECK(a.Update(1.4, true, false, 1, true) == AutoOpen::kOpen);
        AutoOpen b;
        b.Update(1.0, true, false, 0, true);
        CHECK(b.Update(2.0, true, false, 0, true) == AutoOpen::kNone);
    }
    std::printf(failures ? "%d FAILED\n" : "auto-open tests passed\n", failures);
    return failures ? 1 : 0;
}
