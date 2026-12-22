#include "chat.h"

#include "config.h"
#include "hooks.h"
#include "log.h"
#include "signatures.h"

#include <cstdint>
#include <cstring>
#include <string>

namespace prk::chat {

namespace {

// A VS2010 std::string (the game's CRT): the characters inline below 16, else on the heap.
struct GameString {
    union {
        char buf[16];
        const char* ptr;
    };
    uint32_t size;
    uint32_t cap;
    uint32_t alloc; // the allocator's room
};
static_assert(sizeof(GameString) == 0x1C, "VS2010 std::string");

// TextMacro_t (the chat send's last argument; item links typed into a line): two dwords, two strings. Plain
// text: all empty.
struct TextMacro {
    uint32_t a = 0, b = 0;
    GameString s1, s2;
};
static_assert(sizeof(TextMacro) == 0x40, "TextMacro_t");

void SetEmpty(GameString& s)
{
    std::memset(&s, 0, sizeof s);
    s.cap = 15;
}

// Points `s` at `text` for the game to read (it copies what it keeps; nothing frees this).
void SetView(GameString& s, const char* text, size_t len)
{
    std::memset(&s, 0, sizeof s);
    if (len < 16) {
        std::memcpy(s.buf, text, len);
        s.cap = 15;
    } else {
        s.ptr = text;
        s.cap = static_cast<uint32_t>(len);
    }
    s.size = static_cast<uint32_t>(len);
}

std::string Read(const GameString* s)
{
    if (!s || s->size > 0x10000)
        return {};
    return std::string(s->cap >= 16 ? s->ptr : s->buf, s->size);
}

// The window's HTML as plain text: tags out, the few entities back.
std::string Plain(const std::string& html)
{
    std::string out;
    bool tag = false;
    for (size_t i = 0; i < html.size(); ++i) {
        const char c = html[i];
        if (c == '<') {
            if (html.compare(i, 4, "<br>") == 0)
                out += ' ';
            tag = true;
        } else if (c == '>') {
            tag = false;
        } else if (!tag) {
            out += c;
        }
    }
    const struct { const char* from; char to; } entities[] = {{"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&amp;", '&'}};
    for (const auto& e : entities)
        for (size_t p; (p = out.find(e.from)) != std::string::npos;)
            out.replace(p, std::strlen(e.from), 1, e.to);
    return out;
}

using SendFn = void(__thiscall*)(void* group, int window, const GameString* text, int mode, const TextMacro* macro);
using InstanceFn = void*(__cdecl*)();
using PrintFn = void(__thiscall*)(void* node, const GameString* html, int colour);
using GroupPrintFn = void(__thiscall*)(void* node, void* group, int unknown, const GameString* sender,
                                       const GameString* text, int mode, int colour, int flags);

using CommandFn = int(__thiscall*)(void* self, int context, const GameString* line);
CommandFn g_commandOriginal = nullptr;
constexpr int kMaxCommandHandlers = 8;
CommandHandler g_commandHandlers[kMaxCommandHandlers] = {};
int g_commandHandlerCount = 0;

int __fastcall Hook_Command(void* self, void* /*edx*/, int context, const GameString* line)
{
    const std::string text = Read(line);
    if (!text.empty() && text[0] == '/')
        for (int i = 0; i < g_commandHandlerCount; ++i)
            if (g_commandHandlers[i](text.c_str()))
                return 1;
    return g_commandOriginal(self, context, line);
}

SendFn g_send = nullptr;
InstanceFn g_groups = nullptr; // the chat group controller's getter
PrintFn g_printOriginal = nullptr;
GroupPrintFn g_groupPrintOriginal = nullptr;
Listener g_listener = nullptr;
RawListener g_rawListeners[4] = {};
int g_rawListenerCount = 0;

constexpr uint32_t kVicinityId = 0x40000002;
constexpr int kGroupMap = 0x1C, kGroupName = 0x28, kGroupId = 0x48, kGroupAvailable = 0x54;
constexpr int kNodeKey = 0x0C, kNodeGroup = 0x28, kNodeIsNil = 0x2D;

// The first group `is` picks (by its id's two halves), walking the controller's map (each node once; at most a few
// hundred).
template <typename Is>
void* FindGroup(Is&& is)
{
    auto* controller = static_cast<uint8_t*>(g_groups ? g_groups() : nullptr);
    if (!controller)
        return nullptr;
    auto* head = *reinterpret_cast<uint8_t**>(controller + kGroupMap + 4);
    if (!head)
        return nullptr;
    uint8_t* stack[64];
    int depth = 0, seen = 0;
    if (uint8_t* root = *reinterpret_cast<uint8_t**>(head + 4); root && !root[kNodeIsNil])
        stack[depth++] = root;
    while (depth > 0 && seen++ < 4096) {
        uint8_t* node = stack[--depth];
        auto* group = *reinterpret_cast<uint8_t**>(node + kNodeGroup);
        if (group && is(group, *reinterpret_cast<uint32_t*>(group + kGroupId), *reinterpret_cast<uint32_t*>(group + kGroupId + 4)))
            return group;
        for (int side : {0, 8}) {
            uint8_t* child = *reinterpret_cast<uint8_t**>(node + side);
            if (child && !child[kNodeIsNil] && depth < 64)
                stack[depth++] = child;
        }
    }
    return nullptr;
}

// A channel's group. As the game's /t (GUI 0x1009C8D7), the first available group of the channel's type, the low byte
// of its id's second half: 0x82 team, 0x8F raid (the types' colours, "ctch_team" / "ctch_raid": GUI 0x10085320).
void* ChannelGroup(Channel channel)
{
    if (channel == Channel::Vicinity)
        return FindGroup([](const uint8_t*, uint32_t a, uint32_t b) { return a == kVicinityId && b == 0; });
    const uint32_t type = channel == Channel::Team ? 0x82u : 0x8Fu;
    return FindGroup([type](const uint8_t* group, uint32_t, uint32_t b) { return group[kGroupAvailable] && (b & 0xFF) == type; });
}

// [Chat] Debug=1: every line a chat window prints goes into the log as it came, HTML and links included (to
// learn what the server sends, e.g. a team loot roll), combat messages (groups 0x42xxxxxx) left out. Read again
// only when the settings change.
bool Capturing()
{
    static int generation = -1;
    static bool on = false;
    if (const int g = ConfigGeneration(); g != generation) {
        generation = g;
        on = ConfigReadInt(L"Chat", L"Debug", 0) != 0;
    }
    return on;
}

void __fastcall Hook_Print(void* node, void* /*edx*/, const GameString* html, int colour)
{
    if (Capturing())
        Log("[chat] line colour=%d: %s", colour, Read(html).c_str());
    if (g_rawListenerCount) {
        const std::string raw = Read(html);
        for (int i = 0; i < g_rawListenerCount; ++i)
            g_rawListeners[i](raw.c_str(), "", "");
    }
    if (g_listener && g_listener(Plain(Read(html)).c_str(), "", ""))
        return;
    g_printOriginal(node, html, colour);
}

void __fastcall Hook_GroupPrint(void* node, void* /*edx*/, void* group, int unknown, const GameString* sender,
                                const GameString* text, int mode, int colour, int flags)
{
    if (Capturing() && group) {
        auto* g = static_cast<uint8_t*>(group);
        const uint32_t id = *reinterpret_cast<uint32_t*>(g + kGroupId);
        if ((id & 0xFF000000) != 0x42000000)
            Log("[chat] group %08X:%08X \"%s\" from \"%s\" mode=%d colour=%d flags=%X unknown=%d: %s", id,
                *reinterpret_cast<uint32_t*>(g + kGroupId + 4), Read(reinterpret_cast<const GameString*>(g + kGroupName)).c_str(),
                Read(sender).c_str(), mode, colour, flags, unknown, Read(text).c_str());
    }
    if (g_rawListenerCount) {
        const std::string raw = Read(text), who = Read(sender);
        const std::string name = group ? Read(reinterpret_cast<const GameString*>(static_cast<uint8_t*>(group) + kGroupName)) : "";
        for (int i = 0; i < g_rawListenerCount; ++i)
            g_rawListeners[i](raw.c_str(), name.c_str(), who.c_str());
    }
    if (g_listener) {
        const std::string name = group ? Read(reinterpret_cast<const GameString*>(static_cast<uint8_t*>(group) + kGroupName)) : "";
        if (g_listener(Plain(Read(text)).c_str(), name.c_str(), Read(sender).c_str()))
            return;
    }
    g_groupPrintOriginal(node, group, unknown, sender, text, mode, colour, flags);
}

} // namespace

bool Init()
{
    static bool done = false, ok = false;
    if (done)
        return ok;
    done = true;
    uint8_t* send = FindUnique(SIG_CHAT_SEND, "chat group send");
    uint8_t* site = FindUnique(SIG_CHAT_GROUPS, "chat group lookup");
    uint8_t* print = FindUnique(SIG_CHAT_PRINT, "chat line printer");
    uint8_t* groupPrint = FindUnique(SIG_CHAT_GROUP_PRINT, "chat group-message printer");
    if (!send || !site || !print || !groupPrint || site[0] != 0xE8) {
        Log("[chat] unavailable");
        return false;
    }
    g_send = reinterpret_cast<SendFn>(send);
    g_groups = reinterpret_cast<InstanceFn>(site + 5 + *reinterpret_cast<const int32_t*>(site + 1));
    ok = InstallHook("chat line printer", print, &Hook_Print, &g_printOriginal) &&
         InstallHook("chat group-message printer", groupPrint, &Hook_GroupPrint, &g_groupPrintOriginal);
    // Optional: Clarity's slash commands.
    if (uint8_t* command = FindUnique(SIG_CHAT_COMMAND, "chat command line"))
        InstallHook("chat command line", command, &Hook_Command, &g_commandOriginal);
    Log("[chat] %s", ok ? "ready" : "unavailable");
    return ok;
}

void AddCommandHandler(CommandHandler handler)
{
    if (handler && g_commandHandlerCount < kMaxCommandHandlers)
        g_commandHandlers[g_commandHandlerCount++] = handler;
}

bool Say(const char* text)
{
    return SayIn(Channel::Vicinity, text);
}

bool CanSay(Channel channel)
{
    const void* group = g_send ? ChannelGroup(channel) : nullptr;
    return group && static_cast<const uint8_t*>(group)[kGroupAvailable];
}

bool SayIn(Channel channel, const char* text)
{
    if (!g_send || !text || !*text)
        return false;
    void* group = ChannelGroup(channel);
    if (!group || !static_cast<uint8_t*>(group)[kGroupAvailable]) {
        const char* name = channel == Channel::Team ? "team" : channel == Channel::Raid ? "raid" : "vicinity";
        Log("[chat] %s %s - not said: %s", name, group ? "not available" : "not found", text);
        return false;
    }
    GameString line;
    SetView(line, text, std::strlen(text));
    TextMacro macro;
    SetEmpty(macro.s1);
    SetEmpty(macro.s2);
    g_send(group, 0, &line, 0, &macro);
    return true;
}

void AddRawListener(RawListener listener)
{
    if (listener && g_rawListenerCount < 4)
        g_rawListeners[g_rawListenerCount++] = listener;
}

void SetListener(Listener listener)
{
    g_listener = listener;
}

} // namespace prk::chat
