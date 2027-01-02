// widgets.h: the launcher screen's widgets, immediate mode: each frame the screen code calls them in drawing order and
// they draw themselves and report clicks. About ten kinds: panel, button, tile, progress bar, log list, toggle,
// segmented switch, slider, drop-down, a one-line text field and the drop field (with the overlay a drag over the
// window shows), plus badges, a notice and what scrolling needs (an offset the wheel moves, a clip and a bar). Hover
// and press move through damped springs, which gives buttons and tiles their bouncy hover.
// Everything is in points (draw.h).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "draw.h"
#include "text.h"

namespace tpw::ui {

// The pointer and the keyboard, as the screen code collected them from SDL events since the last frame.
struct Input {
    float mouseX = -1e6f, mouseY = -1e6f;
    bool down = false;      // the left button is held
    bool pressed = false;   // it went down since the last frame
    bool released = false;  // it went up since the last frame
    float wheel = 0;        // lines scrolled since the last frame (positive: towards the top)
    std::string typed;      // text typed (or pasted) since the last frame, UTF-8, for a text field being edited
    int erased = 0;         // Backspace presses since the last frame
    bool entered = false;   // Return was pressed since the last frame
};

enum class ButtonKind {
    Go,      // lime: the step forward (Play, the check that unlocks)
    Plain,   // yellow
    Quiet,   // cream: Close, Back
    Danger,  // red: Cancel, Remove
};

enum class Badge { None, Lock, Partial, Check, Warning, Missing };

// What an edition tile shows (texts.h writes the words).
struct TileView {
    std::string title;      // "European edition"
    std::string game;       // "Sim Theme Park, Mac CD", "Theme Park World, PC CD"
    std::string state;      // "Ready to play", "715 of 791 needed files", ...
    std::string detail;     // "Drag in the US Mac CD to unlock", ...
    Rgba accent;            // the tile's header band
    Badge badge = Badge::None;
    float fraction = 0;     // needed files confirmed, for the partial badge and bar
    float footer = 0;       // room kept free at the bottom for the screen's own button (Customized settings)
};

struct LogEntry {
    std::string path;
    std::string status;
    Rgba colour;  // of the status
};

class Ui {
public:
    Ui(Canvas& canvas, Text& text) : canvas_(canvas), text_(text) {}
    Canvas& canvas() { return canvas_; }
    Text& text() { return text_; }

    // Starts a frame: `dt` seconds since the last one.
    void Begin(float dt, const Input& input);
    void End();
    double Time() const { return time_; }
    // False while an overlay covers the widgets being drawn, or while a drag is over the window: they draw but do not
    // react to the pointer.
    void SetInteractive(bool on) { interactive_ = on; }
    bool Interactive() const { return interactive_; }
    // The pointer is over `r` (and inside the clip, while there is one).
    bool Hovered(const Rect& r) const;
    // True while any spring is still moving (the window keeps redrawing until everything rests).
    bool Animating() const { return animating_; }

    // A damped spring per id, moving towards `target`; returns where it is now. Underdamped, so it overshoots a little.
    float Spring(const std::string& id, float target);

    void Panel(const Rect& r, Rgba top, Rgba bottom, float radius = metric::kRadius);
    bool Button(const std::string& id, const Rect& r, std::string_view label, ButtonKind kind, bool enabled = true,
                Style labelStyle = style::kButton);
    // A button with a picture before its label, the two centred together: `icon` draws it in the slot it is given,
    // `iconW` wide and the face's height, which moves with the face as it lifts and presses.
    bool IconButton(const std::string& id, const Rect& r, std::string_view label, ButtonKind kind, float iconW,
                    const std::function<void(const Rect& slot)>& icon);
    // A comfortable width for the label (and a picture `iconW` wide before it, IconButton).
    float ButtonWidth(std::string_view label, float iconW = 0) const;
    // Returns where it drew the tile: `r`, a little grown while the pointer is over it (never while a drag is).
    Rect Tile(const std::string& id, const Rect& r, const TileView& view);
    // Where the last Tile's words end: a button under them goes below.
    float TileTextBottom() const { return tileTextBottom_; }
    // Where the last Tile drew its state line (its words, one or two lines).
    Rect TileStateRect() const { return tileState_; }
    // How much taller than one line the state of a tile `width` wide is (0, or a line when it goes onto two).
    float TileStateExtra(float width, const TileView& view) const;
    // An area of a widget the screen code draws itself (a tile's state line) that takes a click: true when the press
    // and the release both landed on `r` while interactive.
    bool ClickArea(const std::string& id, const Rect& r) { return Clicked(id, r, true); }
    // `fraction` < 0: busy without a known amount (a block sweeps back and forth).
    void ProgressBar(const Rect& r, float fraction);
    // Rows of path and status; keeps the newest row in view unless the player scrolled up.
    void LogList(const std::string& id, const Rect& r, const std::vector<LogEntry>& entries);
    // A switch `r` (about 52 x 30); returns true when it was flipped.
    bool Toggle(const std::string& id, const Rect& r, bool& on, bool enabled = true);
    // A part of a list's row that opens and closes the rest of it (a mod's whole text): pressed anywhere in `r`. Its
    // chevron, `size` wide and centred on (cx, cy), points right while closed and turns to point down while `open`; `r`
    // is tinted while the pointer is over it. Returns true when it was clicked.
    bool Disclosure(const std::string& id, const Rect& r, float cx, float cy, float size, bool open, bool enabled = true);
    // Side by side choices; returns true when the selection changed.
    bool Segmented(const std::string& id, const Rect& r, const std::vector<std::string>& options,
                   const std::vector<bool>& enabled, int& selected);
    // A slider over the whole numbers `low` to `high` in `r` (about 36 high): pressed anywhere on it, its knob follows the
    // pointer while the button is held, and `value` with it. Returns true once, when the button is let go on a value
    // other than the one it went down on (the screen code keeps it then, not at every step of the drag).
    bool Slider(const std::string& id, const Rect& r, int& value, int low, int high, bool enabled = true);
    // A drop-down's field: the chosen option's `label` and a chevron, which turns over while `open`. Returns true when it
    // was clicked (the screen code opens or closes its list, DropList).
    bool Dropdown(const std::string& id, const Rect& r, std::string_view label, bool open, bool enabled = true);
    // A drop-down's open list, for the field `field`: a row an option, `selected` ticked, below the field or above it
    // when there is more room there, kept inside `bounds`. Drawn over everything else, last. Returns true when a row was
    // chosen (`selected` is its index); `close` is set when the list is done: a row was chosen, or the button went down
    // outside it, or the wheel moved. `rows`, when given, gets where each row was drawn.
    bool DropList(const std::string& id, const Rect& field, const Rect& bounds, const std::vector<std::string>& options,
                  int& selected, bool& close, std::vector<Rect>* rows = nullptr);
    // A one-line text field. A click in it starts editing (`editing` set), a press outside it or Return ends it. While
    // editing, what is typed is added as far as it is printable ASCII (the launcher's fonts draw it; other characters
    // are dropped), up to `maxLength` characters, and Backspace takes the last one off. `hint` shows greyed while it is
    // empty. Returns true when `value` changed.
    bool TextField(const std::string& id, const Rect& r, std::string& value, size_t maxLength, std::string_view hint,
                   bool& editing, bool enabled = true);
    // The big dashed field the player drops discs on, its icon's top at `iconTop`. It looks the same while a drag is
    // over the window: DropOverlay shows that.
    void DropField(const Rect& r, float iconTop, bool icon = true);
    // While a drag is over the window (`on`): the whole window dimmed inside a dashed frame, and a card in its middle
    // with the drop icon, `heading`, `line` and `note` (empty: left out). It fades in, and goes as soon as `on` is
    // false. `takes` false: a drop now is turned away, so the frame and card are orange and the icon stays still.
    // Returns the card, or an empty rect when nothing was drawn.
    Rect DropOverlay(const std::string& id, const Rect& window, bool on, std::string_view heading,
                     std::string_view line, std::string_view note, bool takes);
    void DrawBadge(Badge badge, float cx, float cy, float radius, float fraction);
    // A message in a pill at the bottom of the window, wrapped onto as many lines as it needs (up to three; a longer
    // one is cut on its third). NoticeRect is where Notice draws it; Notice returns that rect.
    Rect NoticeRect(const Rect& window, std::string_view message);
    Rect Notice(const Rect& window, std::string_view message, Rgba fill);

    // Content taller than its view: how far it is scrolled, in points from its top (0 to `maxOffset`). The wheel over
    // `area` moves it `step` points a line. Content not drawn the frame before (a box opened again) starts at its top.
    // With `bar`, the track its ScrollBar is drawn in, and `shown`, how much of the content is in view (in the offset's
    // unit), the bar can be dragged as well: by its thumb, or pressed anywhere on its track to bring the thumb there.
    float Scroll(const std::string& id, const Rect& area, float step, float maxOffset, const Rect& bar = {}, float shown = 0);
    // Moves that view down by `by` points from the next frame on, kept within it by Scroll.
    void ScrollBy(const std::string& id, float by) { offsets_[id].offset += by; }
    // Drawing, and the pointer the widgets see, kept inside `r` until Unclip.
    void Clip(const Rect& r);
    void Unclip();
    // A bar in `track` showing where the view is: `shown` of `total` in view, scrolled `offset` (all in one unit).
    void ScrollBar(const Rect& track, float shown, float total, float offset, Rgba trackColour);

private:
    // The state's lines in a tile with `width` for its words, and their style (Tile).
    std::vector<std::string> TileState(const TileView& view, float width, Style& state) const;
    bool DrawButton(const std::string& id, const Rect& r, std::string_view label, ButtonKind kind, bool enabled,
                    Style labelStyle, float iconW, const std::function<void(const Rect& slot)>* icon);
    // The drop field's icon: a tray, and an arrow dropping into it, `size` square from `top`; `k` 1 is the lime of a
    // drop taken, and `bounce` how far the arrow bobs.
    void DropIcon(float cx, float top, float size, float k, float bounce, Rgba ink);

    struct SpringState {
        float x = 0, v = 0;
        uint64_t frame = 0;
        bool seen = false;
    };
    struct ScrollState {
        float offset = 0;
        uint64_t frame = 0;   // the frame it was last drawn in
        float grab = 0;       // while its bar is dragged: where on the thumb the pointer holds it, from the thumb's top
    };
    // True when the press and the release both landed on `r` while interactive.
    bool Clicked(const std::string& id, const Rect& r, bool enabled);

    Canvas& canvas_;
    Text& text_;
    Input input_;
    float dt_ = 0;
    float tileTextBottom_ = 0;   // TileTextBottom
    Rect tileState_;             // TileStateRect
    double time_ = 0;
    uint64_t frame_ = 0;
    bool interactive_ = true;
    bool animating_ = false;
    bool clipped_ = false;
    Rect clip_;            // while clipped_
    std::string active_;   // the widget the button went down on
    std::unordered_map<std::string, SpringState> springs_;
    std::unordered_map<std::string, float> scroll_;   // log lists: rows hidden above the top
    std::unordered_map<std::string, bool> follow_;    // log lists: keep the newest row in view
    std::unordered_map<std::string, ScrollState> offsets_;   // Scroll: points hidden above the top
    int sliderStart_ = 0;  // Slider: the value of the one being dragged (active_) when the button went down
};

}  // namespace tpw::ui
