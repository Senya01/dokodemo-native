#include "gameplay/controller_input.h"
#include "gameplay/controller_input_win32.h"
#include "gameplay/profile_date.h"
#include "gameplay/nickname_owner.h"
#include "gameplay/room_options.h"
#include "gameplay/room_notebook_diary.h"
#include "gameplay/room_menu.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <Xinput.h>

#include <cstddef>
#include <cstdio>
#include <iterator>
#include <iterator>
#include <stdexcept>

using namespace dokodemo::gameplay;

namespace {
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

class SampleSource final : public ControllerSource {
public:
    unsigned calls = 0;
    std::optional<ControllerRead> next;
    std::optional<ControllerRead> ReadOne() override { ++calls; return next; }
};

// One original raw source bit per game bit, low to high. Derived from
// BOOT 52DE4..52E70; Stage3 independently checked all low16 values against
// the original instruction words (controller_mask_original_word_vs_pure).
std::uint32_t ExpectedButtons(std::uint32_t raw) {
    constexpr unsigned source_bits[] = {4, 6, 7, 5, 13, 14, 12, 15, 8, 9, 0, 3};
    std::uint32_t result = 0;
    for (unsigned bit = 0; bit < 12; ++bit)
        if (raw & (1u << source_bits[bit])) result |= 1u << bit;
    return result;
}

// A complete traversal of each signed stick axis. The other axis follows
// a different permutation so swapping axes cannot pass the test.
void CheckAnalogTransfer() {
    SampleSource host;
    std::optional<ControllerSample> retained;
    ControllerFields fields{};
    std::array<unsigned,256> histogram_x{},histogram_y{};
    unsigned diagonal=0;
    for (unsigned i=0;i<65536;++i) {
        const auto j=(257u*i+15973u)&65535u;
        const auto x=std::int16_t(int(i)-32768);
        const auto y=std::int16_t(int(j)-32768);
        const auto sample=MapXInputGamepad(0,x,y);
        host.next=ControllerRead{1,sample};
        const auto published=PollController(true,host,retained,fields);
        const auto hx=fields.axes[2],hy=fields.axes[3];
        const unsigned expected_y=j ? (65536u-j)>>8 : 255;
        Require(published==0u && !fields.buttons && fields.axes[0]==128 && fields.axes[1]==128 &&
                hx==(i>>8) && hy==expected_y,"Analog sample changed on transfer");
        ++histogram_x[hx];
        ++histogram_y[hy];
        diagonal+=hx==hy;
    }
    for (unsigned bin=0;bin<256;++bin) {
        Require(histogram_x[bin]==256 && histogram_y[bin]==256u+(bin==255)-(bin==0),
                "Incorrect stick bin width");
    }
    Require(host.calls==65536,"An analog pair was polled more than once");
    std::printf("Input axes %u bins 256 %u %u %u %u equal %u\n",
                host.calls,histogram_x.front(),histogram_x.back(),
                histogram_y.front(),histogram_y.back(),diagonal);
}

void CheckReconnect(const std::array<std::uint32_t,4096>& states) {
    for (unsigned mode=0;mode<2;++mode) {
        unsigned protected_masks=0,neutral=0,rearmed=0;
        for (auto mask:states) {
            ControllerButtonLatch latch;
            Require(latch.Read(mask)==mask,"A new input was suppressed");
            if (mode==0) latch.Reset();
            else Require(latch.Read({})==0,"A missing sample produced a button");
            Require(latch.Read({})==0,"A repeated missing sample produced a button");
            if (mask) {
                // Both the original chord and a different nonempty chord
                // stay suppressed until an observed all-up sample.
                const auto different=mask==0x2000u?0x4000u:0x2000u;
                Require(!latch.Read(mask) && !latch.Read(different) && !latch.Read(mask),
                        "A held chord escaped before an all-up sample");
                ++protected_masks;
            }
            Require(!latch.Read(0),"Neutral input produced a button");
            ++neutral;
            Require(latch.Read(mask)==mask && latch.Read(mask)==mask,
                    "A neutral sample failed to arm the next chord");
            ++rearmed;
        }
        std::printf("Input reconnect %u held %u neutral %u rearmed %u\n",mode,protected_masks,neutral,rearmed);
    }
}

// Synthetic samples only. Keep the same direction down across an unplug
// while the birth-year selector opens, then reconnect with a different chord.
void CheckBirthdayHandoff() {
    WindowsKeyboard keys;
    ControllerButtonLatch pad;
    const auto input=[&](std::optional<std::uint32_t> sample) {
        return keys.Read() | pad.Read(sample);
    };
    const auto down=MapXInputGamepad(XINPUT_GAMEPAD_DPAD_DOWN,32767,32767).buttons;
    const auto chord=MapXInputGamepad(XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_B,-32768,-32768).buttons;
    const auto neutral=MapXInputGamepad(0,32767,-32768).buttons;
    const auto buttons=input(down);
    Require(buttons==0x40 && chord==0x2010 && !neutral,"Stick position changed digital input");
    DirectionRepeats caller;
    caller.Tick(buttons);
    ProfileDateEditor editor;
    editor.Open(2026,{},buttons,false,caller.samples());
    constexpr int extended=1<<24;
    keys.Press(VK_DOWN,extended);
    editor.Step(input(down));
    editor.Step(input(std::nullopt));
    for (unsigned i=0;i<8;++i) {
        const auto held=input(chord);
        Require(held==down,"Reconnect interrupted keyboard input or leaked a button");
        editor.Step(held);
    }
    Require(editor.editing() && editor.cursor()==54,"Lost birthday selector during reconnect");
    keys.Press(VK_RETURN,0);
    editor.Step(input(chord)); // Down has age eleven, so no movement is due.
    Require(editor.closing() && editor.cursor()==54,"A stale repeat changed the confirmed year");
    keys.Release(VK_RETURN,0);
    keys.Release(VK_DOWN,extended);
    for (unsigned i=0;i<10;++i) editor.Step(input(chord));
    Require(editor.mode()==4 && editor.visible_date().year==1980,"Wrong birthday after unplug");
    for (unsigned i=0;i<10;++i) editor.Step(input(neutral));
    editor.Step(input(chord));
    Require(editor.closing() && editor.cursor()==11,"Fresh pad Up and Circle failed to choose December");
}

void CheckPhoneHandoff() {
    // Match the message loop's translation check before dispatching keydown.
    // Use the phone editor directly, without posting any Windows messages.
    constexpr int repeat=1<<30, extended=1<<24;
    const auto circle=MapXInputGamepad(XINPUT_GAMEPAD_B,0,0).buttons;
    WindowsKeyboard keys;
    ControllerButtonLatch pad;
    NicknameEditor phone;
    const auto buttons=[&](unsigned sample) { return keys.Read() | pad.Read(sample); };
    const auto type=[&](unsigned key,int flags) {
        const bool translate=keys.CanPress(key,flags);
        keys.Press(key,flags);
        if (!translate) return false;
        return key==VK_BACK ? phone.EraseLast() : phone.AppendCommitted("7");
    };
    keys.Press('7',0); // Held before the phone request.
    keys.Press(VK_RETURN,0);
    keys.Press(VK_RETURN,extended);
    phone.OpenPhone("12",buttons(circle));
    for (unsigned i=0;i<9;++i) {
        if (i==4) keys.Press(VK_BACK,0);
        const bool editing=phone.editing();
        phone.Step(buttons(circle));
        if (!editing && phone.editing()) keys.BeginTextEntry();
    }
    Require(phone.editing() && phone.text()=="12","Phone did not open on the previous digits");
    Require(!type('7',repeat) && !type('7',repeat) && !type(VK_BACK,repeat) &&
            phone.text()=="12","A held key changed the next profile field");
    keys.Release(VK_RETURN,0);
    const auto held=buttons(0);
    Require(held==circle,"Text entry cleared the other Return key");
    phone.Step(held);
    keys.Release(VK_RETURN,extended);
    phone.Step(buttons(0));
    Require(phone.text()=="12","The original confirmation entered a digit");
    keys.Release('7',0);
    Require(type('7',0) && type('7',repeat) && phone.text()=="1277",
            "A new digit did not repeat in the same field");
    keys.Release(VK_BACK,0);
    Require(type(VK_BACK,0) && type(VK_BACK,repeat) && phone.text()=="12",
            "A new Backspace did not repeat in the same field");
    phone.Step(buttons(circle));
    Require(phone.text()=="125","Fresh pad confirmation did not type the center digit");
    Require(phone.se_mask()==((1u<<4)|(1u<<7)),"Mixed phone edits lost an effect");
    phone.Step(buttons(0));
    Require(phone.se_mask()==0,"Typed phone effects persisted into another update");
}

void CheckMixedReversal() {
    constexpr int extended = 1 << 24;
    struct Pair { unsigned key, tap, pad, direction; };
    constexpr Pair pairs[]{
        {VK_RIGHT,0x20,XINPUT_GAMEPAD_DPAD_LEFT,0x80},
        {VK_LEFT,0x80,XINPUT_GAMEPAD_DPAD_RIGHT,0x20},
        {VK_DOWN,0x40,XINPUT_GAMEPAD_DPAD_UP,0x10},
        {VK_UP,0x10,XINPUT_GAMEPAD_DPAD_DOWN,0x40}
    };
    for (const auto& pair : pairs) {
        const auto pad = MapXInputGamepad(std::uint16_t(pair.pad | XINPUT_GAMEPAD_A |
                                                       XINPUT_GAMEPAD_RIGHT_SHOULDER),0,0).buttons;
        for (bool tap : {false,true}) {
            WindowsKeyboard keys;
            WindowsButtonLatch input;
            keys.Press(pair.key,extended);
            // Roll Control through the arrow release. It has no game bit.
            keys.Press(VK_CONTROL,0);
            if (tap) keys.Release(pair.key,extended);
            keys.Release(VK_CONTROL,0);
            const auto expected = 0x4200u | pair.direction | (tap ? 0u : pair.tap);
            Require(input.Read(keys,pad)==expected,"Wrong mixed reversal or lost face/shoulder");
            if (!tap) keys.Release(pair.key,extended);
            Require(!input.Read(keys,0),"Mixed direction leaked into the next sample");
        }
        // An older pad direction cannot erase a newly completed keyboard tap.
        WindowsKeyboard keys;
        WindowsButtonLatch input;
        Require(input.Read(keys,pad)==pad,"Initial pad chord");
        keys.Press(pair.key,extended);
        keys.Release(pair.key,extended);
        Require(input.Read(keys,pad)==(pad | pair.tap),"Older pad direction suppressed a fresh tap");
    }

    // At root row zero Right is checked before either Left or Cross.
    for (bool cross : {false,true}) {
        WindowsKeyboard keys;
        WindowsButtonLatch input;
        RoomMenu menu;
        menu.Open(0);
        for (unsigned i=0;i<10;++i) menu.Step(input.Read(keys,0));
        keys.Press(VK_RIGHT,extended);
        keys.Release(VK_RIGHT,extended);
        const auto pad = MapXInputGamepad(std::uint16_t(XINPUT_GAMEPAD_DPAD_LEFT |
                                                       (cross ? XINPUT_GAMEPAD_A : 0)),0,0);
        menu.Step(input.Read(keys,pad.buttons));
        Require(menu.effects()==std::vector<unsigned>{5,14},"Earlier Right swallowed menu cancellation");
        for (unsigned i=0;i<9;++i) Require(!menu.Step(input.Read(keys,0)),"Menu closed early");
        Require(menu.Step(input.Read(keys,0))==-1 && !menu.active(),"Wrong menu cancellation result");
    }
}

void CheckOptionsReversal() {
    // Use the same opening interval as OptionsButtonHandoff. Keep both
    // faces and the shoulder held across the wipe on each input path.
    constexpr int extended=1<<24;
    const auto mapped=[](unsigned direction) {
        constexpr unsigned chord=XINPUT_GAMEPAD_B|XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_RIGHT_SHOULDER;
        return MapXInputGamepad(std::uint16_t(chord|direction),0,0).buttons;
    };
    for (bool vertical : {true,false}) {
        WindowsKeyboard keys;
        keys.Press(VK_RETURN,0);
        keys.Press(VK_ESCAPE,0);
        keys.Press('R',0);
        RoomOptions keyboard, pad;
        keyboard.Open(keys.Read());
        pad.Open(mapped(0));
        for (unsigned i=0;i<37;++i) {
            keyboard.Step(keys.Read(),i==36);
            pad.Step(mapped(0),i==36);
        }
        const unsigned first=vertical ? VK_DOWN : VK_RIGHT;
        const unsigned last=vertical ? VK_UP : VK_LEFT;
        const unsigned direction=vertical ? XINPUT_GAMEPAD_DPAD_UP : XINPUT_GAMEPAD_DPAD_LEFT;
        // The pad has already reversed by the first poll. The keyboard
        // receives the earlier press and release between the same polls.
        keys.Press(first,extended);
        keys.Release(first,extended);
        keys.Press(last,extended);
        keyboard.Step(keys.Read(),true);
        pad.Step(mapped(direction),true);
        const std::array<int,3> expected{vertical ? 2 : 1,3,3};
        Require(pad.interactive() && pad.cursor()==(vertical ? 2 : 0) && pad.values()==expected &&
                keyboard.interactive() && keyboard.cursor()==pad.cursor() && keyboard.values()==expected,
                "A released arrow reversed the first Options input");
        Require(keyboard.TakeEffects()==std::vector<unsigned>{12,6} &&
                pad.TakeEffects()==std::vector<unsigned>{12,6} && keys.Read()==mapped(direction),
                "Opening replayed a held face or lost the new direction");
    }

    WindowsKeyboard keys;
    keys.Press(VK_DOWN,extended);
    keys.Press(VK_UP,extended);
    Require(keys.Read()==0x50,"Suppressed genuinely opposing holds");
    keys.Reset();
    keys.Press(VK_DOWN,extended);
    keys.Release(VK_DOWN,extended);
    keys.Press(VK_UP,extended);
    keys.Release(VK_UP,extended);
    Require(keys.Read()==0x50 && !keys.Read(),"Two completed taps changed or repeated");
}

void CheckFocusOverlays() {
    const auto right = MapXInputGamepad(XINPUT_GAMEPAD_DPAD_RIGHT,0,0).buttons;
    const auto tap = [](WindowsKeyboard& keys,unsigned key) {
        const int flags = key == VK_RIGHT ? 1 << 24 : 0;
        Require(keys.Press(key,flags) && keys.Release(key,flags),"Overlay key mapping");
    };
    for (bool together : {false,true}) {
        WindowsKeyboard keys;
        WindowsButtonLatch input;
        RoomOptions options;
        RoomNotebookDiary diary;
        options.Open(0);
        diary.Open(0,2026,11,20,18);
        // Feed the same samples to each owner at the end of its opening wipe.
        const auto step = [&] {
            const auto buttons = input.Read(keys,right);
            options.Step(buttons,true);
            diary.Step(buttons);
        };
        step();
        Require(options.interactive() && diary.ready() && diary.page_count()==1,"Overlay opening");
        input.Reset(keys);
        tap(keys,VK_RIGHT);
        if (together) tap(keys,VK_ESCAPE);
        step(); // Publish the lost release. The old D-pad hold remains blocked.
        Require(options.values()[0]==2 && diary.ready(),"Skipped focus release");
        if (!together) tap(keys,VK_ESCAPE);
        step(); // Right edits the slider and stops at the diary boundary.
        Require(options.interactive() && options.values()[0]==3 && diary.ready() &&
                options.TakeEffects()==std::vector<unsigned>{12,6} &&
                diary.TakeEffects()==std::vector<unsigned>{12},"Wrong directional priority");
        step();
        if (together) {
            Require(options.interactive() && options.values()[0]==3 && diary.ready() &&
                    options.TakeEffects().empty() && diary.TakeEffects().empty(),
                    "A simultaneous Back was replayed");
        } else {
            Require(options.closing() && options.values()[0]==2 && diary.closing() &&
                    options.TakeEffects()==std::vector<unsigned>{5,12} &&
                    diary.TakeEffects()==std::vector<unsigned>{5,12},
                    "A deferred direction swallowed the next Back");
        }
    }

    // A keyboard tap, one neutral observation, then a rearmed pad press.
    // These are two physical sources of the same logical Right button.
    WindowsKeyboard keys;
    WindowsButtonLatch input;
    RoomOptions options;
    options.Open(0);
    const auto step = [&](unsigned pad) { options.Step(input.Read(keys,pad),true); };
    step(right);
    input.Reset(keys);
    tap(keys,VK_RIGHT);
    step(0);
    step(0);
    step(right);
    step(right);
    Require(options.values()[0]==4 && options.TakeEffects()==std::vector<unsigned>{12,6,6},
            "A deferred tap erased the release before the next pad press");
    step(0);
    step(0);
    tap(keys,VK_ESCAPE);
    step(0);
    Require(options.closing(),"Input remained delayed after idle");
}

void CheckWindowsPad() {
    // Enumerate by input object bit. Each index ties an independent
    // physical position to the raw button consumed by 52DE4..52E70.
    struct Button { unsigned physical, raw; };
    constexpr Button cases[]{
        {XINPUT_GAMEPAD_DPAD_UP,0x0010}, {XINPUT_GAMEPAD_DPAD_DOWN,0x0040},
        {XINPUT_GAMEPAD_DPAD_LEFT,0x0080}, {XINPUT_GAMEPAD_DPAD_RIGHT,0x0020},
        {XINPUT_GAMEPAD_B,0x2000}, {XINPUT_GAMEPAD_A,0x4000},
        {XINPUT_GAMEPAD_Y,0x1000}, {XINPUT_GAMEPAD_X,0x8000},
        {XINPUT_GAMEPAD_LEFT_SHOULDER,0x0100}, {XINPUT_GAMEPAD_RIGHT_SHOULDER,0x0200},
        {XINPUT_GAMEPAD_BACK,0x0001}, {XINPUT_GAMEPAD_START,0x0008},
    };
    SampleSource source;
    std::optional<ControllerSample> retained;
    ControllerFields fields{};
    std::array<unsigned,4096> hits{};
    std::array<std::uint32_t,4096> states{};
    for (unsigned raw=0;raw<65536;++raw) {
        std::uint32_t expected=0,game=0;
        for (unsigned bit=0;bit<std::size(cases);++bit) {
            if (!(raw&cases[bit].physical)) continue;
            expected|=cases[bit].raw;
            game|=1u<<bit;
        }
        const auto mapped=MapXInputGamepad(std::uint16_t(raw),0,0);
        Require(mapped.buttons==expected && mapped.analog_x==128 && mapped.analog_y==128,
                "Physical XInput positions mapped incorrectly");
        source.next=ControllerRead{1,mapped};
        Require(PollController(true,source,retained,fields)==game && fields.buttons==game,
                "A mapped button chord changed on the way to the game");
        ++hits[game];
        states[game]=mapped.buttons;
    }
    for (auto count:hits) Require(count==16,"Unmapped Windows bits changed the delivered input");
    Require(source.calls==65536,"Missing Windows button polls");
    for (unsigned bit=0;bit<std::size(cases);++bit)
        std::printf("Input button %u host %u raw %u delivered %u aliases %u\n",bit,
                    cases[bit].physical,states[std::size_t{1}<<bit],1u<<bit,hits[std::size_t{1}<<bit]);
    std::printf("Input masks %u chords %u aliases %u\n",source.calls,unsigned(hits.size()),hits[0]);
    CheckAnalogTransfer();
    CheckReconnect(states);
    CheckBirthdayHandoff();
    CheckPhoneHandoff();
    CheckOptionsReversal();
    CheckFocusOverlays();
    const auto low=MapXInputGamepad(0,-32768,32767), high=MapXInputGamepad(0,32767,-32768);
    Require(low.analog_x==0 && low.analog_y==0 && high.analog_x==255 && high.analog_y==255,
            "Wrong XInput endpoints or Y sign");

    ControllerButtonLatch pad;
    for (unsigned i=0;i<3;++i) {
        const auto confirm=MapXInputGamepad(XINPUT_GAMEPAD_B,0,0).buttons;
        Require(pad.Read(confirm)==0x2000,"XInput confirmation lost");
        pad.Reset(); // focus loss or suspend
        Require(pad.Read({})==0 && pad.Read(confirm)==0 && pad.Read(confirm)==0,
                "Missing OS sample armed a held button after reconnect");
        Require(pad.Read(0)==0 && pad.Read(confirm)==0x2000,
                "Neutral hardware sample did not re-arm controls");
        Require(pad.Read({})==0 && pad.Read(confirm)==0 && pad.Read(0)==0,
                "Disconnect did not suppress stale controls");
    }
    unsigned attached=0;
    for (unsigned index=0;index<XUSER_MAX_COUNT;++index) {
        XINPUT_STATE state{};
        const auto before=XInputGetState(index,&state);
        XInputController controller(index);
        const auto sample=controller.ReadOne();
        const auto after=XInputGetState(index,&state);
        if (before==ERROR_DEVICE_NOT_CONNECTED && after==before)
            Require(!sample,"Disconnected Windows device fabricated neutral input");
        if (sample) {
            Require(sample->returned==1 && sample->sample.has_value(),"Invalid Windows sample shape");
            ++attached;
        }
    }
    Require(!XInputController(XUSER_MAX_COUNT).ReadOne(),"Out of range Windows index was admitted");
    std::printf("Windows XInput API sampled once per index, attached devices %u/4. No device input was injected.\n",attached);
}

void CheckKeyChords() {
    // Each index is a delivered game bit in BOOT 52DE4..52E70 order.
    struct Binding { unsigned key, button; };
    constexpr Binding bindings[]{
        {VK_UP,0x10},{VK_DOWN,0x40},{VK_LEFT,0x80},{VK_RIGHT,0x20},
        {VK_RETURN,0x2000},{VK_ESCAPE,0x4000},{'T',0x1000},{VK_TAB,0x8000},
        {'L',0x0100},{'R',0x0200},{VK_F2,0x0001},{VK_SPACE,0x0008},
    };
    for (unsigned key=0; key<256; ++key) {
        unsigned expected=0;
        for (const auto& binding : bindings)
            if (binding.key==key) expected=binding.button;
        WindowsKeyboard keys;
        Require(keys.Press(key,0)==(expected!=0) && keys.Read()==expected &&
            keys.Release(key,0)==(expected!=0) && !keys.Read(), "Windows key mapping");
    }
    SampleSource source;
    std::optional<ControllerSample> retained;
    ControllerFields fields{};
    std::array<unsigned, std::size(bindings)> counts{};
    for (unsigned chord=0; chord<(1u<<std::size(bindings)); ++chord) {
        WindowsKeyboard keys;
        unsigned expected=0;
        for (unsigned bit=0; bit<std::size(bindings); ++bit) {
            if (!(chord&(1u<<bit))) continue;
            const auto& binding = bindings[bit];
            Require(keys.Press(binding.key,0),"Unmapped game button");
            expected |= binding.button;
            ++counts[bit];
        }
        const auto mask=keys.Read();
        Require(mask==expected && keys.Read()==mask,"Held keyboard chord");
        source.next=ControllerRead{1,ControllerSample{mask,128,128}};
        Require(PollController(true,source,retained,fields)==chord && fields.buttons==chord,
                "Keyboard chord changed on the way to the game");
        for (auto it=std::rbegin(bindings); it!=std::rend(bindings); ++it) {
            if (!(expected&it->button)) continue;
            keys.Release(it->key,0);
            expected &= ~it->button;
            Require(keys.Read()==expected,"Chord lost another key on release");
        }
        Require(!keys.Read(),"Release did not clear the last key");
    }
    for (unsigned bit=0; bit<std::size(bindings); ++bit) {
        Require(counts[bit]==2048,"Missing keyboard combinations");
        std::printf("Keyboard button %u key %u raw %u delivered %u chords %u\n",bit,
                    bindings[bit].key,bindings[bit].button,1u<<bit,counts[bit]);
    }
    std::printf("Keyboard keys 256 bindings %u chords %u\n",unsigned(counts.size()),source.calls);
}

void CheckKeyPairs() {
    constexpr auto extended = 1 << 24, repeat = 1 << 30;
    struct Key { std::uintptr_t key; std::uint32_t button; };
    constexpr Key pairs[] {
        {VK_UP,0x10}, {VK_RIGHT,0x20}, {VK_DOWN,0x40}, {VK_LEFT,0x80}, {VK_RETURN,0x2000}
    };
    unsigned orders = 0, taps = 0, resets = 0;
    for (const auto& pair : pairs) {
        for (const auto first : {0,extended}) {
            for (const auto lifted : {0,extended}) {
                WindowsKeyboard keys;
                Require(keys.Press(pair.key, first) && keys.Read()==pair.button, "Initial press");
                Require(keys.Press(pair.key, first ^ extended) && keys.Read()==pair.button, "Second key");
                Require(keys.Release(pair.key, lifted) && keys.Read()==pair.button, "Lost other key");
                Require(!keys.CanPress(pair.key, lifted | repeat) &&
                    keys.CanPress(pair.key, (lifted ^ extended) | repeat), "Wrong repeat owner");
                Require(keys.Release(pair.key, lifted ^ extended) && !keys.Read(), "Stuck physical key");
                ++orders;
            }
            WindowsKeyboard keys;
            keys.Press(pair.key, first);
            keys.Release(pair.key, first);
            Require(keys.Read()==pair.button && !keys.Read(), "Tap must last one frame");
            ++taps;
        }
    }
    for (std::uintptr_t key = 0; key < 256; ++key) {
        for (const auto first : {0,extended}) {
            WindowsKeyboard keys;
            Require(keys.CanPress(key, first), "Fresh key blocked");
            keys.Press(key, first);
            Require(keys.CanPress(key, first | repeat) &&
                !keys.CanPress(key, (first ^ extended) | repeat), "Wrong translation after press");
            keys.Reset();
            Require(!keys.CanPress(key, first | repeat), "Stale repeat can still generate text");
            keys.Press(key, first | repeat);
            Require(!keys.Read() && !keys.CanPress(key, first | repeat), "Stale press after focus loss");
            keys.Press(key, first);
            Require(keys.CanPress(key, first | repeat), "Fresh press did not restore translation");
            keys.Release(key, first);
            Require(!keys.CanPress(key, first | repeat), "Release did not clear repeat");
            ++resets;
        }
    }
    WindowsKeyboard keys;
    Require(!keys.CanPress(256,0) && !keys.Press(256,0) && !keys.Release(256,0) &&
        !keys.CanPress(UINTPTR_MAX,repeat) && !keys.Read(), "Key outside the Windows table");
    std::printf("Keyboard orders %u taps %u reset variants %u\n",orders,taps,resets);
}

void Run() {
    SampleSource source;
    std::optional<ControllerSample> retained;
    ControllerFields fields{{1, 2, 3, 4}, 0xCAFE};
    auto poll = [&] { return PollController(true, source, retained, fields); };
    auto fieldsUntouched = [&] {
        return fields.axes == std::array<std::uint8_t, 4>{1, 2, 3, 4}
            && fields.buttons == 0xCAFE;
    };
    Require(PollController(false, source, retained, fields) == 0u && !source.calls &&
        fieldsUntouched(), "disabled input called host or published fields");
    Require(!poll() && source.calls == 1 && fieldsUntouched(), "unavailable device");
    source.next = ControllerRead{0, ControllerSample{0, 127, 128}};
    Require(!poll() && !retained && fieldsUntouched(), "used sample from a zero return");
    for (std::uint32_t low = 0; low <= 65535; ++low) {
        source.next = ControllerRead{1, ControllerSample{0xFFFF0000u | low, 255, 0}};
        auto value = poll();
        Require(value == ExpectedButtons(low) && fields.buttons == *value &&
            fields.axes == std::array<std::uint8_t, 4>{128, 128, 255, 0},
            "source button permutation/axis transfer");
    }
    source.next = ControllerRead{-1, ControllerSample{0x2010, 100, 202}};
    Require(poll() == 0x11u && fields.axes[2] == 100 && fields.axes[3] == 202,
        "source consumes supplied bytes on any nonzero return");
    source.next.reset();
    Require(!poll() && retained && retained->buttons == 0x2010, "host failure changed retention");
    source.next = ControllerRead{0, ControllerSample{0, 50, 60}};
    Require(poll() == 0x11u && fields.axes[2] == 100 && fields.axes[3] == 202,
        "zero result did not retain the prior sample");
    source.next = ControllerRead{-1, std::nullopt};
    Require(!poll() && !retained && fields.buttons == 0x11 && fields.axes[2] == 100,
        "unknown bytes fabricated on failed nonzero read");
    // Two empty reads, every low word with the upper bits set, then
    // four transitions between present, missing and retained data.
    Require(source.calls==65542,"Unexpected calls to the input source");
    std::printf("Input poll calls %u masks %u disabled 1 initial 2 retained 4\n",source.calls,source.calls-6);
}
}

int main() {
    try {
        CheckMixedReversal();
        Run();
        CheckWindowsPad();
        CheckKeyPairs();
        CheckKeyChords();
        std::puts("Controller poll passed: 65536 Windows and 65536 source button combinations, retention and reconnect.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
