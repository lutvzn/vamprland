// Generated, do not edit. To update: blood run vamprland.core.abi.main > shim/abi.h
#ifndef VAMPRLAND_ABI_H
#define VAMPRLAND_ABI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t Action;
enum { Action_Terminal = 0, Action_CycleWidth = 1, Action_CloseWindow = 2, Action_Quit = 3 };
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

enum { Event_Quit = 0, Event_OutputAdded = 1, Event_OutputResized = 2, Event_OutputRemoved = 3, Event_WindowOpened = 4, Event_WindowMapped = 5, Event_WindowUnmapped = 6, Event_Pressed = 7, Event_Frame = 8 };
typedef struct Event {
    uint32_t tag;
    union {
        struct {
            uint64_t id;
            int32_t w;
            int32_t h;
        } OutputAdded;
        struct {
            uint64_t id;
            int32_t w;
            int32_t h;
        } OutputResized;
        struct {
            uint64_t id;
        } OutputRemoved;
        struct {
            uint64_t id;
        } WindowOpened;
        struct {
            uint64_t id;
        } WindowMapped;
        struct {
            uint64_t id;
        } WindowUnmapped;
        struct {
            Action action;
        } Pressed;
        struct {
            uint64_t output;
            uint64_t time_ns;
        } Frame;
    } payload;
} Event;
_Static_assert(sizeof(Event) == 24, "Event: size");
_Static_assert(_Alignof(Event) == 8, "Event: align");
_Static_assert(offsetof(Event, tag) == 0, "Event.tag: offset");
_Static_assert(offsetof(Event, payload) == 8, "Event.payload: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.id) == 8, "Event.payload.OutputAdded.id: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.w) == 16, "Event.payload.OutputAdded.w: offset");
_Static_assert(offsetof(Event, payload.OutputAdded.h) == 20, "Event.payload.OutputAdded.h: offset");
_Static_assert(offsetof(Event, payload.OutputResized.id) == 8, "Event.payload.OutputResized.id: offset");
_Static_assert(offsetof(Event, payload.OutputResized.w) == 16, "Event.payload.OutputResized.w: offset");
_Static_assert(offsetof(Event, payload.OutputResized.h) == 20, "Event.payload.OutputResized.h: offset");
_Static_assert(offsetof(Event, payload.OutputRemoved.id) == 8, "Event.payload.OutputRemoved.id: offset");
_Static_assert(offsetof(Event, payload.WindowOpened.id) == 8, "Event.payload.WindowOpened.id: offset");
_Static_assert(offsetof(Event, payload.WindowMapped.id) == 8, "Event.payload.WindowMapped.id: offset");
_Static_assert(offsetof(Event, payload.WindowUnmapped.id) == 8, "Event.payload.WindowUnmapped.id: offset");
_Static_assert(offsetof(Event, payload.Pressed.action) == 8, "Event.payload.Pressed.action: offset");
_Static_assert(offsetof(Event, payload.Frame.output) == 8, "Event.payload.Frame.output: offset");
_Static_assert(offsetof(Event, payload.Frame.time_ns) == 16, "Event.payload.Frame.time_ns: offset");

enum { Command_Configure = 0, Command_Focus = 1, Command_Close = 2, Command_Bar = 3, Command_Schedule = 4, Command_Render = 5 };
typedef struct Command {
    uint32_t tag;
    union {
        struct {
            uint64_t id;
            int32_t w;
            int32_t h;
        } Configure;
        struct {
            uint64_t id;
        } Focus;
        struct {
            uint64_t id;
        } Close;
        struct {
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
_Static_assert(sizeof(Command) == 24, "Command: size");
_Static_assert(_Alignof(Command) == 8, "Command: align");
_Static_assert(offsetof(Command, tag) == 0, "Command.tag: offset");
_Static_assert(offsetof(Command, payload) == 8, "Command.payload: offset");
_Static_assert(offsetof(Command, payload.Configure.id) == 8, "Command.payload.Configure.id: offset");
_Static_assert(offsetof(Command, payload.Configure.w) == 16, "Command.payload.Configure.w: offset");
_Static_assert(offsetof(Command, payload.Configure.h) == 20, "Command.payload.Configure.h: offset");
_Static_assert(offsetof(Command, payload.Focus.id) == 8, "Command.payload.Focus.id: offset");
_Static_assert(offsetof(Command, payload.Close.id) == 8, "Command.payload.Close.id: offset");
_Static_assert(offsetof(Command, payload.Bar.x) == 8, "Command.payload.Bar.x: offset");
_Static_assert(offsetof(Command, payload.Bar.y) == 12, "Command.payload.Bar.y: offset");
_Static_assert(offsetof(Command, payload.Bar.w) == 16, "Command.payload.Bar.w: offset");
_Static_assert(offsetof(Command, payload.Bar.h) == 20, "Command.payload.Bar.h: offset");
_Static_assert(offsetof(Command, payload.Schedule.output) == 8, "Command.payload.Schedule.output: offset");
_Static_assert(offsetof(Command, payload.Render.output) == 8, "Command.payload.Render.output: offset");

#endif
