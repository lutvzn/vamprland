// Generated, do not edit. To update: blood run vamprland.core.abi.main > shim/abi.h
#ifndef VAMPRLAND_ABI_H
#define VAMPRLAND_ABI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t Action;
enum { Action_Terminal = 0, Action_Lock = 1, Action_CloseWindow = 2, Action_Quit = 3, Action_FocusLeft = 4, Action_FocusRight = 5, Action_FocusUp = 6, Action_FocusDown = 7, Action_MoveLeft = 8, Action_MoveRight = 9, Action_StackIn = 10, Action_StackOut = 11, Action_CycleWidth = 12, Action_Fullscreen = 13, Action_Overview = 14, Action_OpenSelection = 15, Action_NavLeft = 16, Action_NavRight = 17, Action_NavUp = 18, Action_NavDown = 19, Action_Back = 20, Action_Keyboard = 21, Action_WorkspaceUp = 22, Action_WorkspaceDown = 23, Action_MoveToWorkspaceUp = 24, Action_MoveToWorkspaceDown = 25, Action_FocusMonitorLeft = 26, Action_FocusMonitorRight = 27, Action_MoveToMonitorLeft = 28, Action_MoveToMonitorRight = 29, Action_CreateOutput = 30 };
_Static_assert(sizeof(Action) == 4, "Action: size");
_Static_assert(_Alignof(Action) == 4, "Action: align");

typedef struct Binding {
    uint32_t mods;
    uint32_t keysym;
    Action action;
} Binding;
_Static_assert(sizeof(Binding) == 12, "Binding: size");
_Static_assert(_Alignof(Binding) == 4, "Binding: align");
_Static_assert(offsetof(Binding, mods) == 0, "Binding.mods: offset");
_Static_assert(offsetof(Binding, keysym) == 4, "Binding.keysym: offset");
_Static_assert(offsetof(Binding, action) == 8, "Binding.action: offset");

typedef uint32_t Style;
enum { Style_Floor = 0, Style_Space = 1, Style_Frame = 2, Style_Band = 3, Style_Title = 4, Style_Close = 5, Style_Search = 6, Style_Panel = 7, Style_Icon = 8, Style_Dot = 9, Style_Grid = 10, Style_App = 11, Style_Grip = 12, Style_Button = 13 };
_Static_assert(sizeof(Style) == 4, "Style: size");
_Static_assert(_Alignof(Style) == 4, "Style: align");

enum { Event_Quit = 0, Event_OutputAdded = 1, Event_OutputChanged = 2, Event_OutputRemoved = 3, Event_OutputArea = 4, Event_WindowOpened = 5, Event_WindowMapped = 6, Event_WindowUnmapped = 7, Event_WindowParent = 8, Event_WindowSized = 9, Event_WindowFullscreen = 10, Event_WindowClicked = 11, Event_WindowApp = 12, Event_OutputClicked = 13, Event_UiKey = 14, Event_UiDown = 15, Event_UiMoved = 16, Event_UiHeld = 17, Event_UiUp = 18, Event_UiCancelled = 19, Event_UiScrolled = 20, Event_PadAdded = 21, Event_PadRemoved = 22, Event_PadButton = 23, Event_PadPointed = 24, Event_Swiped = 25, Event_Touchscreen = 26, Event_Pressed = 27, Event_Frame = 28 };
typedef struct Event {
    uint32_t tag;
    union {
        struct {
            uint64_t id;
            uint64_t key;
            int32_t x;
            int32_t w;
            int32_t h;
        } OutputAdded;
        struct {
            uint64_t id;
            int32_t x;
            int32_t w;
            int32_t h;
        } OutputChanged;
        struct {
            uint64_t id;
        } OutputRemoved;
        struct {
            uint64_t id;
            int32_t x;
            int32_t y;
            int32_t w;
            int32_t h;
        } OutputArea;
        struct {
            uint64_t id;
            uint64_t parent;
        } WindowOpened;
        struct {
            uint64_t id;
            uint64_t parent;
        } WindowMapped;
        struct {
            uint64_t id;
        } WindowUnmapped;
        struct {
            uint64_t id;
            uint64_t parent;
        } WindowParent;
        struct {
            uint64_t id;
            int32_t w;
            int32_t h;
            int32_t min_w;
            int32_t min_h;
        } WindowSized;
        struct {
            uint64_t id;
            bool on;
        } WindowFullscreen;
        struct {
            uint64_t id;
        } WindowClicked;
        struct {
            uint64_t id;
            uint64_t app;
        } WindowApp;
        struct {
            uint64_t id;
        } OutputClicked;
        struct {
            uint32_t sym;
            uint32_t ch;
        } UiKey;
        struct {
            uint64_t output;
            int32_t x;
            int32_t y;
            bool touch;
        } UiDown;
        struct {
            int32_t x;
            int32_t y;
        } UiMoved;
        struct {
            uint64_t output;
            int32_t steps;
        } UiScrolled;
        struct {
            uint64_t id;
        } PadAdded;
        struct {
            uint64_t id;
        } PadRemoved;
        struct {
            uint64_t id;
            uint32_t code;
            bool down;
        } PadButton;
        struct {
            uint64_t id;
        } PadPointed;
        struct {
            uint32_t fingers;
            int32_t dx;
            int32_t dy;
            bool done;
        } Swiped;
        struct {
            bool on;
        } Touchscreen;
        struct {
            Action action;
        } Pressed;
        struct {
            uint64_t output;
            uint64_t time_ns;
        } Frame;
    } payload;
} Event;
_Static_assert(sizeof(Event) == 40, "Event: size");
_Static_assert(_Alignof(Event) == 8, "Event: align");
_Static_assert(offsetof(Event, tag) == 0, "Event.tag: offset");
_Static_assert(offsetof(Event, payload) == 8, "Event.payload: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.id) == 8, "Event.payload.OutputAdded.id: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.key) == 16, "Event.payload.OutputAdded.key: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.x) == 24, "Event.payload.OutputAdded.x: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.w) == 28, "Event.payload.OutputAdded.w: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.h) == 32, "Event.payload.OutputAdded.h: offset");
_Static_assert(offsetof(Event, payload.OutputChanged.id) == 8, "Event.payload.OutputChanged.id: offset");
_Static_assert(offsetof(Event, payload.OutputChanged.x) == 16, "Event.payload.OutputChanged.x: offset");
_Static_assert(offsetof(Event, payload.OutputChanged.w) == 20, "Event.payload.OutputChanged.w: offset");
_Static_assert(offsetof(Event, payload.OutputChanged.h) == 24, "Event.payload.OutputChanged.h: offset");
_Static_assert(offsetof(Event, payload.OutputRemoved.id) == 8, "Event.payload.OutputRemoved.id: offset");
_Static_assert(offsetof(Event, payload.OutputArea.id) == 8, "Event.payload.OutputArea.id: offset");
_Static_assert(offsetof(Event, payload.OutputArea.x) == 16, "Event.payload.OutputArea.x: offset");
_Static_assert(offsetof(Event, payload.OutputArea.y) == 20, "Event.payload.OutputArea.y: offset");
_Static_assert(offsetof(Event, payload.OutputArea.w) == 24, "Event.payload.OutputArea.w: offset");
_Static_assert(offsetof(Event, payload.OutputArea.h) == 28, "Event.payload.OutputArea.h: offset");
_Static_assert(offsetof(Event, payload.WindowOpened.id) == 8, "Event.payload.WindowOpened.id: offset");
_Static_assert(offsetof(Event, payload.WindowOpened.parent) == 16, "Event.payload.WindowOpened.parent: offset");
_Static_assert(offsetof(Event, payload.WindowMapped.id) == 8, "Event.payload.WindowMapped.id: offset");
_Static_assert(offsetof(Event, payload.WindowMapped.parent) == 16, "Event.payload.WindowMapped.parent: offset");
_Static_assert(offsetof(Event, payload.WindowUnmapped.id) == 8, "Event.payload.WindowUnmapped.id: offset");
_Static_assert(offsetof(Event, payload.WindowParent.id) == 8, "Event.payload.WindowParent.id: offset");
_Static_assert(offsetof(Event, payload.WindowParent.parent) == 16, "Event.payload.WindowParent.parent: offset");
_Static_assert(offsetof(Event, payload.WindowSized.id) == 8, "Event.payload.WindowSized.id: offset");
_Static_assert(offsetof(Event, payload.WindowSized.w) == 16, "Event.payload.WindowSized.w: offset");
_Static_assert(offsetof(Event, payload.WindowSized.h) == 20, "Event.payload.WindowSized.h: offset");
_Static_assert(offsetof(Event, payload.WindowSized.min_w) == 24, "Event.payload.WindowSized.min_w: offset");
_Static_assert(offsetof(Event, payload.WindowSized.min_h) == 28, "Event.payload.WindowSized.min_h: offset");
_Static_assert(offsetof(Event, payload.WindowFullscreen.id) == 8, "Event.payload.WindowFullscreen.id: offset");
_Static_assert(offsetof(Event, payload.WindowFullscreen.on) == 16, "Event.payload.WindowFullscreen.on: offset");
_Static_assert(offsetof(Event, payload.WindowClicked.id) == 8, "Event.payload.WindowClicked.id: offset");
_Static_assert(offsetof(Event, payload.WindowApp.id) == 8, "Event.payload.WindowApp.id: offset");
_Static_assert(offsetof(Event, payload.WindowApp.app) == 16, "Event.payload.WindowApp.app: offset");
_Static_assert(offsetof(Event, payload.OutputClicked.id) == 8, "Event.payload.OutputClicked.id: offset");
_Static_assert(offsetof(Event, payload.UiKey.sym) == 8, "Event.payload.UiKey.sym: offset");
_Static_assert(offsetof(Event, payload.UiKey.ch) == 12, "Event.payload.UiKey.ch: offset");
_Static_assert(offsetof(Event, payload.UiDown.output) == 8, "Event.payload.UiDown.output: offset");
_Static_assert(offsetof(Event, payload.UiDown.x) == 16, "Event.payload.UiDown.x: offset");
_Static_assert(offsetof(Event, payload.UiDown.y) == 20, "Event.payload.UiDown.y: offset");
_Static_assert(offsetof(Event, payload.UiDown.touch) == 24, "Event.payload.UiDown.touch: offset");
_Static_assert(offsetof(Event, payload.UiMoved.x) == 8, "Event.payload.UiMoved.x: offset");
_Static_assert(offsetof(Event, payload.UiMoved.y) == 12, "Event.payload.UiMoved.y: offset");
_Static_assert(offsetof(Event, payload.UiScrolled.output) == 8, "Event.payload.UiScrolled.output: offset");
_Static_assert(offsetof(Event, payload.UiScrolled.steps) == 16, "Event.payload.UiScrolled.steps: offset");
_Static_assert(offsetof(Event, payload.PadAdded.id) == 8, "Event.payload.PadAdded.id: offset");
_Static_assert(offsetof(Event, payload.PadRemoved.id) == 8, "Event.payload.PadRemoved.id: offset");
_Static_assert(offsetof(Event, payload.PadButton.id) == 8, "Event.payload.PadButton.id: offset");
_Static_assert(offsetof(Event, payload.PadButton.code) == 16, "Event.payload.PadButton.code: offset");
_Static_assert(offsetof(Event, payload.PadButton.down) == 20, "Event.payload.PadButton.down: offset");
_Static_assert(offsetof(Event, payload.PadPointed.id) == 8, "Event.payload.PadPointed.id: offset");
_Static_assert(offsetof(Event, payload.Swiped.fingers) == 8, "Event.payload.Swiped.fingers: offset");
_Static_assert(offsetof(Event, payload.Swiped.dx) == 12, "Event.payload.Swiped.dx: offset");
_Static_assert(offsetof(Event, payload.Swiped.dy) == 16, "Event.payload.Swiped.dy: offset");
_Static_assert(offsetof(Event, payload.Swiped.done) == 20, "Event.payload.Swiped.done: offset");
_Static_assert(offsetof(Event, payload.Touchscreen.on) == 8, "Event.payload.Touchscreen.on: offset");
_Static_assert(offsetof(Event, payload.Pressed.action) == 8, "Event.payload.Pressed.action: offset");
_Static_assert(offsetof(Event, payload.Frame.output) == 8, "Event.payload.Frame.output: offset");
_Static_assert(offsetof(Event, payload.Frame.time_ns) == 16, "Event.payload.Frame.time_ns: offset");

enum { Command_Configure = 0, Command_Place = 1, Command_Raise = 2, Command_Focus = 3, Command_Close = 4, Command_Overview = 5, Command_Preview = 6, Command_Item = 7, Command_Items = 8, Command_PadGrab = 9, Command_PadClick = 10, Command_CreateOutput = 11, Command_Bar = 12, Command_Schedule = 13, Command_Render = 14 };
typedef struct Command {
    uint32_t tag;
    union {
        struct {
            uint64_t id;
            int32_t w;
            int32_t h;
            bool fullscreen;
        } Configure;
        struct {
            uint64_t id;
            uint64_t output;
            int32_t x;
            int32_t y;
        } Place;
        struct {
            uint64_t id;
            bool over;
        } Raise;
        struct {
            uint64_t id;
        } Focus;
        struct {
            uint64_t id;
        } Close;
        struct {
            bool on;
        } Overview;
        struct {
            uint64_t id;
            uint64_t output;
            int32_t x;
            int32_t y;
            int32_t w;
            int32_t h;
            bool live;
        } Preview;
        struct {
            uint64_t output;
            uint32_t slot;
            Style style;
            bool selected;
            int32_t x;
            int32_t y;
            int32_t w;
            int32_t h;
            uint64_t text;
            uint64_t icon;
            uint64_t window;
        } Item;
        struct {
            uint64_t output;
            uint32_t below;
            uint32_t above;
        } Items;
        struct {
            uint64_t id;
            bool on;
        } PadGrab;
        struct {
            bool down;
        } PadClick;
        struct {
            uint64_t output;
            int32_t x;
            int32_t y;
            int32_t w;
            int32_t h;
        } Bar;
        struct {
            uint64_t output;
        } Schedule;
        struct {
            uint64_t output;
        } Render;
    } payload;
} Command;
_Static_assert(sizeof(Command) == 72, "Command: size");
_Static_assert(_Alignof(Command) == 8, "Command: align");
_Static_assert(offsetof(Command, tag) == 0, "Command.tag: offset");
_Static_assert(offsetof(Command, payload) == 8, "Command.payload: offset");
_Static_assert(offsetof(Command, payload.Configure.id) == 8, "Command.payload.Configure.id: offset");
_Static_assert(offsetof(Command, payload.Configure.w) == 16, "Command.payload.Configure.w: offset");
_Static_assert(offsetof(Command, payload.Configure.h) == 20, "Command.payload.Configure.h: offset");
_Static_assert(offsetof(Command, payload.Configure.fullscreen) == 24, "Command.payload.Configure.fullscreen: offset");
_Static_assert(offsetof(Command, payload.Place.id) == 8, "Command.payload.Place.id: offset");
_Static_assert(offsetof(Command, payload.Place.output) == 16, "Command.payload.Place.output: offset");
_Static_assert(offsetof(Command, payload.Place.x) == 24, "Command.payload.Place.x: offset");
_Static_assert(offsetof(Command, payload.Place.y) == 28, "Command.payload.Place.y: offset");
_Static_assert(offsetof(Command, payload.Raise.id) == 8, "Command.payload.Raise.id: offset");
_Static_assert(offsetof(Command, payload.Raise.over) == 16, "Command.payload.Raise.over: offset");
_Static_assert(offsetof(Command, payload.Focus.id) == 8, "Command.payload.Focus.id: offset");
_Static_assert(offsetof(Command, payload.Close.id) == 8, "Command.payload.Close.id: offset");
_Static_assert(offsetof(Command, payload.Overview.on) == 8, "Command.payload.Overview.on: offset");
_Static_assert(offsetof(Command, payload.Preview.id) == 8, "Command.payload.Preview.id: offset");
_Static_assert(offsetof(Command, payload.Preview.output) == 16, "Command.payload.Preview.output: offset");
_Static_assert(offsetof(Command, payload.Preview.x) == 24, "Command.payload.Preview.x: offset");
_Static_assert(offsetof(Command, payload.Preview.y) == 28, "Command.payload.Preview.y: offset");
_Static_assert(offsetof(Command, payload.Preview.w) == 32, "Command.payload.Preview.w: offset");
_Static_assert(offsetof(Command, payload.Preview.h) == 36, "Command.payload.Preview.h: offset");
_Static_assert(offsetof(Command, payload.Preview.live) == 40, "Command.payload.Preview.live: offset");
_Static_assert(offsetof(Command, payload.Item.output) == 8, "Command.payload.Item.output: offset");
_Static_assert(offsetof(Command, payload.Item.slot) == 16, "Command.payload.Item.slot: offset");
_Static_assert(offsetof(Command, payload.Item.style) == 20, "Command.payload.Item.style: offset");
_Static_assert(offsetof(Command, payload.Item.selected) == 24, "Command.payload.Item.selected: offset");
_Static_assert(offsetof(Command, payload.Item.x) == 28, "Command.payload.Item.x: offset");
_Static_assert(offsetof(Command, payload.Item.y) == 32, "Command.payload.Item.y: offset");
_Static_assert(offsetof(Command, payload.Item.w) == 36, "Command.payload.Item.w: offset");
_Static_assert(offsetof(Command, payload.Item.h) == 40, "Command.payload.Item.h: offset");
_Static_assert(offsetof(Command, payload.Item.text) == 48, "Command.payload.Item.text: offset");
_Static_assert(offsetof(Command, payload.Item.icon) == 56, "Command.payload.Item.icon: offset");
_Static_assert(offsetof(Command, payload.Item.window) == 64, "Command.payload.Item.window: offset");
_Static_assert(offsetof(Command, payload.Items.output) == 8, "Command.payload.Items.output: offset");
_Static_assert(offsetof(Command, payload.Items.below) == 16, "Command.payload.Items.below: offset");
_Static_assert(offsetof(Command, payload.Items.above) == 20, "Command.payload.Items.above: offset");
_Static_assert(offsetof(Command, payload.PadGrab.id) == 8, "Command.payload.PadGrab.id: offset");
_Static_assert(offsetof(Command, payload.PadGrab.on) == 16, "Command.payload.PadGrab.on: offset");
_Static_assert(offsetof(Command, payload.PadClick.down) == 8, "Command.payload.PadClick.down: offset");
_Static_assert(offsetof(Command, payload.Bar.output) == 8, "Command.payload.Bar.output: offset");
_Static_assert(offsetof(Command, payload.Bar.x) == 16, "Command.payload.Bar.x: offset");
_Static_assert(offsetof(Command, payload.Bar.y) == 20, "Command.payload.Bar.y: offset");
_Static_assert(offsetof(Command, payload.Bar.w) == 24, "Command.payload.Bar.w: offset");
_Static_assert(offsetof(Command, payload.Bar.h) == 28, "Command.payload.Bar.h: offset");
_Static_assert(offsetof(Command, payload.Schedule.output) == 8, "Command.payload.Schedule.output: offset");
_Static_assert(offsetof(Command, payload.Render.output) == 8, "Command.payload.Render.output: offset");

#endif
