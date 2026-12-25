// Checks controller setup's logic (sdk/runtime/core/pad_capture.h): which input answers each request, and the
// mapping file. Exit status 0 when every check passes.
#include <cstdio>
#include <string>

#include "core/pad_capture.h"

using namespace input;

static int failed = 0;
static void Check(const char* what, const std::string& got, const std::string& want) {
    if (got == want) return;
    failed++;
    std::printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got.c_str(), want.c_str());
}

// a controller with 12 buttons, a hat and the axes given, fed to one capture 16 ms at a time
struct Rig {
    RawPad p;
    Capture c;
    explicit Rig(std::vector<int> axes) {
        p.axes = axes, p.buttons.assign(12, 0), p.hats.assign(1, 0);
        c.Start(p);
    }
    bool Tick(Want w, Bind& b, int n = 1) {
        bool done = false;
        for (int i = 0; i < n; i++) done = c.Update(p, w, 16, b) || done;
        return done;
    }
    // an axis through these values, then what the capture said ("..." while it waits)
    std::string Axis(Want w, int i, std::vector<int> through) {
        Bind b;
        Tick(w, b);
        bool done = false;
        for (int v : through) p.axes[size_t(i)] = v, done = Tick(w, b, 3) || done;
        done = Tick(w, b, 10) || done;
        return done ? b.kind == Bind::Kind::None ? "none" : b.Text() : "...";
    }
    std::string Button(Want w, int i) {
        Bind b;
        Tick(w, b);
        p.buttons[size_t(i)] = 1;
        if (Tick(w, b, 5)) return "answered before release";
        p.buttons[size_t(i)] = 0;
        return Tick(w, b, 10) ? b.kind == Bind::Kind::None ? "none" : b.Text() : "...";
    }
};

int main() {
    Check("button", Rig({0, 0}).Button(Want::Button, 3), "b3");
    Check("button for a stick", Rig({0, 0}).Button(Want::Stick, 3), "none");
    {
        Rig r({0, 0});
        Bind b;
        r.Tick(Want::Button, b);
        r.p.hats[0] = 4;
        r.Tick(Want::Button, b, 3);
        r.p.hats[0] = 0;
        r.Tick(Want::Button, b, 10);
        Check("hat down", b.Text(), "h0.4");
    }
    Check("stick right", Rig({0, 0}).Axis(Want::Stick, 0, {12000, 32767, 9500, 100}), "a0");
    Check("stick reversed", Rig({0, 0}).Axis(Want::Stick, 1, {-32768, 0}), "a1~");
    Check("stick off centre", Rig({0, 2500}).Axis(Want::Stick, 1, {32767, 2500}), "a1");
    Check("stick held", Rig({0, 0}).Axis(Want::Stick, 0, {32767, 32767, 32767}), "...");
    Check("nudge", Rig({0, 0}).Axis(Want::Stick, 0, {12000, 0}), "...");
    Check("D-pad as an axis", Rig({0, 0}).Axis(Want::Button, 1, {-32768, 0}), "-a1");
    Check("trigger of its own", Rig({0, -32768}).Axis(Want::Trigger, 1, {0, 32767, -32768}), "a1");
    Check("trigger from the top", Rig({0, 32767}).Axis(Want::Trigger, 1, {-32768, 32767}), "a1~");
    Check("trigger, rest not known", Rig({0, 0}).Axis(Want::Trigger, 1, {-31000, 0, 32767, -32768}), "a1");
    Check("shared trigger axis, one way", Rig({0, 0}).Axis(Want::Trigger, 1, {32767, 0}), "+a1");
    Check("shared trigger axis, the other", Rig({0, 0}).Axis(Want::Trigger, 1, {-32768, 0}), "-a1");
    Check("trigger as a button", Rig({0, 0}).Button(Want::Trigger, 6), "b6");
    {  // a trigger that reports a button and an axis, the button first
        Rig r({0, -32768});
        Bind b;
        r.Tick(Want::Trigger, b);
        r.p.buttons[6] = 1;
        r.Tick(Want::Trigger, b);
        r.p.axes[1] = 32767;
        r.Tick(Want::Trigger, b);
        r.p.buttons[6] = 0;
        r.Tick(Want::Trigger, b);
        r.p.axes[1] = -32768;
        Check("trigger with a button", r.Tick(Want::Trigger, b, 10) ? b.Text() : "...", "a1");
    }
    {  // held from the last question: only a new press counts
        Rig r({0, 0});
        Bind b;
        r.p.buttons[2] = 1;
        r.Tick(Want::Button, b, 100);
        r.p.buttons[2] = 0;
        Check("held from before", r.Tick(Want::Button, b, 20) ? b.Text() : "...", "...");
        Check("then a new one", r.Button(Want::Button, 5), "b5");
    }
    {  // an axis whose first report was wrong settles at its real rest
        Rig r({0, 0});
        Bind b;
        r.p.axes[1] = -32768;
        r.Tick(Want::Button, b, 100);
        Check("wrong first report", r.Button(Want::Button, 1), "b1");
    }

    using K = Bind::Kind;
    const Bind up{K::Axis, 1, 0, -1, false}, down{K::Axis, 1, 0, 1, false}, whole{K::Axis, 1, 0, 1, true};
    Check("halves apart", up.Overlaps(down) ? "yes" : "no", "no");
    Check("half of a whole", up.Overlaps(whole) ? "yes" : "no", "yes");

    const std::string g(32, '1');
    const std::string line = MappingLine(g, "Pad, blue", {{K::Button, 2}, {}, {K::Button, 0}}, "Windows");
    Check("line", line, g + ",Pad  blue,a:b2,x:b0,platform:Windows,");
    Check("new file", WithMapping("", line, g, "Windows"), line + "\n");
    const std::string other = "# mine\n" + std::string(32, '2') + ",Other,a:b0,platform:Windows,\n" + g + ",Pad,a:b9,platform:Linux,\n";
    Check("others stay", WithMapping(other, line, g, "Windows"), other + line + "\n");
    Check("replaced", WithMapping(other + g + ",Pad,a:b1,platform:Windows,", line, g, "Windows"), other + line + "\n");
    Check("replaced, CRLF", WithMapping(g + ",Pad,a:b1,platform:Windows,\r\n", line, g, "Windows"), line + "\n");

    if (failed) return std::printf("%d failed\n", failed), 1;
    std::puts("pad capture: ok");
    return 0;
}
