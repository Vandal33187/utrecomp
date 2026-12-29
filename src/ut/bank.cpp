// The bank and the loan shark of the mod "Gameplay Extras", two people from Hyrule's market who are in Laina's shop: the one who
// kneels on a rug keeps the bank (as he does in Majora's Mask), the bald one with the sack on his back lends money. They
// are put together from the game's own files, see people.cpp. To talk to them there's a sign with each that isn't drawn.
// The texts are put over one of Laina's that the game doesn't use.
//
// Money in the bank stays there when Link dies. A loan costs a fifth more. The next trial is free, each one after that
// adds another tenth of what was lent. After ten minutes half of what Link finds goes to the loan shark, and after fifteen now and then a bomb comes along.

#include <string>

#include "ap.h"
#include "game.h"
#include "ut.h"

using namespace game;

#define message_state func_800ECA88
#define message_button func_800E8008
#define message_next func_800EC530
#define message_close func_800E80EC
#define actor_kill func_80028C5C
#define play_sound func_800DB72C
#define set_up_solid func_8008796C
extern "C" {
recomp_func_t message_state; // (messages)
recomp_func_t message_button; // (play), true once the text can go on
recomp_func_t message_next; // (play, text)
recomp_func_t message_close; // (play)
recomp_func_t actor_kill; // (actor)
recomp_func_t set_up_solid;
recomp_func_t play_sound; // (sound, place, 4, frequency, volume, echo)
}

namespace {
constexpr int scene_shop = 0x1D, scene_rest = 0x28, actor_sign = 0x39, actor_bomb = 0x10, category_props = 6, sign_banker = 0x5F09, sign_shark = 0x5E09; // oblong signs
constexpr uint32_t sign_text = 0x170, actor_text = 0x10E, actor_draw = 0x134, actor_scale = 0x50;
constexpr Vec place{ 103, 2, -659 };
constexpr int yaw = 0x0000; // to where he looks
constexpr Vec counter{ place.x, place.y, place.z + 24 }; // the sign, people have to be near that
constexpr int text_unused = 0x405F;
constexpr uint32_t play_messages = 0x20D8, play_text = 0xFE88, play_text_id = 0x103D0, play_text_size = 0x103D8, play_message_mode = 0x103DC, play_choice = 0x104BD;
constexpr uint32_t play_shown_text = 0x103DE;
constexpr int choosing = 4, waiting = 5; // for an answer, and for whoever asked
constexpr uint32_t play_pressed = 0x20, button_b = 0x4000;

// ---- the account, in the unused words of two scenes' flags, see also dpad.cpp ----

constexpr uint32_t account = save_scenes + 0x10, account_age = account + 0x1C;
constexpr uint32_t mark = 0xB0000000, any_loan = 0x08000000;
constexpr int most_lent = 100;
constexpr int most = 9999, frames_a_second = 20, cut_after = 600, bombs_after = 900, bomb_every = 120; // seconds

struct Account {
    int money = 0, debt = 0, owed = 0; // owed: seconds of playing since it was lent
    int lent = 0, runs = 0; // how much, and the trials started since then
};
Account load(uint8_t* rdram) {
    uint32_t a = word(rdram, account), b = word(rdram, account_age);
    if ((a & 0xF0000000) != mark) return {};
    if ((b & 0xF0000000) != mark) b = 0;
    Account now{ (int)(a >> 14 & 0x3FFF), (int)(a & 0x3FFF), (int)(b & 0xFFF), (int)(b >> 12 & 0x7F), (int)(b >> 19 & 0xFF) };
    if ((b & any_loan) == 0) { // from when there were only three loans
        constexpr int loans[] = { 0, 20, 50, 100 };
        now.lent = loans[b >> 12 & 3];
        now.runs = std::min((int)(b >> 14 & 0x3FF), 0xFF);
    }
    return now;
}
void store(uint8_t* rdram, const Account& a) {
    MEM_W(0, at(account)) = (int32_t)(mark | (uint32_t)a.money << 14 | (uint32_t)a.debt);
    MEM_W(0, at(account_age)) = (int32_t)(mark | any_loan | (uint32_t)a.runs << 19 | (uint32_t)a.lent << 12 | (uint32_t)a.owed);
}

int wallet(uint8_t* rdram) { return MEM_H(0, at(save_rupees)) + MEM_H(0, at(save_new_rupees)); }
int wallet_size(uint8_t* rdram) {
    int kind = (word(rdram, save + 0x8C) & word(rdram, 0x8010CB80)) >> MEM_BU(0, at(0x8010CBB8));
    return MEM_HU(0, at(0x8010CBBC + (kind + 0x10) * 2));
}
int counted = -1; // what was in the wallet the last time
void change_wallet(uint8_t* rdram, int by) {
    MEM_H(0, at(save_new_rupees)) += (int16_t)by;
    counted = -1;
}

// ---- talking ----

enum Page { Menu, PutIn, TakeOut, Offer, Result }; // the three in the middle ask for a number
Page page = Menu;
bool talking = false, with_shark = false;
std::string result;

std::string red(int amount) { return "\x05\x41" + std::to_string(amount) + " Rupees\x05\x40"; }
std::string choose(std::initializer_list<const char*> choices) {
    std::string out = choices.size() == 3 ? "\x1C\x05\x42" : "\x1B\x05\x42";
    for (const char* choice : choices) out += (choice == *choices.begin() ? "" : "\1") + std::string(choice);
    return out + "\x05\x40";
}

// The number is set digit by digit, as at the bank in Majora's Mask
constexpr int digits = 3;
int number = 0, digit = 0;
bool asks_number() { return page == PutIn || page == TakeOut || page == Offer; }

int limit(uint8_t* rdram) {
    Account a = load(rdram);
    int have = wallet(rdram), space = std::max(wallet_size(rdram) - have, 0), top = 999;
    if (page == PutIn) top = std::min(have, most - a.money);
    if (page == TakeOut) top = std::min(space, a.money);
    if (page == Offer) top = a.debt > 0 ? std::min(have, a.debt) : most_lent;
    return std::clamp(top, 0, 999);
}
void start_number(uint8_t* rdram) {
    digit = 0;
    number = page == Offer && load(rdram).debt > 0 ? limit(rdram) : 0;
}

std::string digits_text() {
    std::string out, now = std::to_string(1000 + number).substr(1);
    for (int i = 0; i < digits; i++) out += std::string(i == digit ? "\x05\x41" : "\x05\x43") + now[i];
    return out;
}
std::string number_line() { return "\1     " + digits_text() + "\x05\x40 Rupees\1\x9F Decide   \xA0 Never mind"; }

std::string text(uint8_t* rdram) {
    Account a = load(rdram);
    switch (page) {
        case Menu: return "You have " + red(a.money) + " with me.\1" + choose({ "Deposit", "Withdraw", "Nothing" });
        case PutIn: return "How much will you leave here?" + number_line();
        case TakeOut: return "Of " + red(a.money) + ", how much?" + number_line();
        case Offer:
            if (a.debt > 0) return "Heh! You owe me " + red(a.debt) + ".\1How much do I get?" + number_line();
            return "I've got a sackful! How much?\1Up to " + red(most_lent) + "." + number_line();
        default: return result;
    }
}

// The choice of the menu, or the number
void choose_one(uint8_t* rdram, int choice) {
    Account a = load(rdram);
    int have = wallet(rdram);
    Page now = page;
    page = Result;
    result = "Come back any time.\1My arms get tired, but never my\1memory.";
    if (now == Offer) result = a.debt > 0 ? "Tick, tock! It only gets more." : "Suit yourself! You know where\1to find me.";
    if (now == Menu) {
        if (choice == 0) page = PutIn;
        else if (choice == 1) page = TakeOut;
        if (page == TakeOut && a.money == 0) page = Result, result = "There is nothing here with your\1name on it.";
        if (page == PutIn && have <= 0) page = Result, result = "But your wallet is empty!";
        if (page == TakeOut && wallet_size(rdram) <= have) page = Result, result = "Your wallet is full!";
        start_number(rdram);
        return;
    }
    if (choice <= 0) {
        if (now == Offer && a.debt > 0 && have <= 0) result = "With an empty wallet?\1" "Don't waste my time!";
        return;
    }
    if (now == PutIn) {
        int amount = std::min({ choice, have, most - a.money });
        a.money += amount;
        change_wallet(rdram, -amount);
        result = "I'll look after your " + red(amount) + ".\1That makes " + red(a.money) + ".";
    } else if (now == TakeOut) {
        int space = std::max(wallet_size(rdram) - have, 0), amount = std::min({ choice, space, a.money });
        a.money -= amount;
        change_wallet(rdram, amount);
        result = "Here are your " + red(amount) + ".\1" + red(a.money) + " stay here.";
    } else if (a.debt == 0) {
        int amount = std::min(choice, most_lent), fits = std::min(amount, std::max(wallet_size(rdram) - have, 0));
        if (!ut::bank_on) amount = fits;
        if (amount == 0) {
            result = "Your wallet is full! What do you\1need me for?";
            return;
        }
        a.debt = amount + (amount + 4) / 5;
        a.owed = a.runs = 0;
        a.lent = amount;
        a.money = std::min(a.money + amount - fits, most);
        change_wallet(rdram, fits);
        result = "There you go, " + red(amount) + "!" + (fits < amount ? "\1What didn't fit is at the bank." : "") +
                 "\4" "You owe me " + red(a.debt) + ".\1After your next trial, each one\1adds another tenth." "\4" "After ten minutes, half of what\1you find is mine. And then I get\1angry...";
    } else {
        int amount = std::min({ choice, have, a.debt });
        a.debt -= amount;
        change_wallet(rdram, -amount);
        result = a.debt == 0 ? "That's all of it.\1" "A pleasure doing business!" : "That's " + red(amount) + ".\1" + red(a.debt) + " to go. Hurry!";
    }
    store(rdram, a);
}

void show_text(uint8_t* rdram, uint32_t play, const std::string& now) {
    for (size_t i = 0; i < now.size(); i++) MEM_B(0, at(play + play_text + i)) = now[i];
    MEM_W(0, at(play + play_text_size)) = (int32_t)now.size();
}
std::string whole_text(uint8_t* rdram) { return text(rdram) + (asks_number() ? "\x0B\x02" : "\x02"); }

// The game shows its own copy of the text, made when the text opened. The digits in it are the only three with a color each.
void show_digits(uint8_t* rdram, uint32_t play) {
    std::string now = digits_text();
    auto letter = [&](size_t i) -> int8_t& { return MEM_B(0, at(play + play_shown_text + i)); };
    for (size_t start = 0; start + now.size() <= 200; start++) {
        bool here = true;
        for (size_t i = 0; i < now.size() && here; i += 3) {
            here = letter(start + i) == 5 && letter(start + i + 2) >= '0' && letter(start + i + 2) <= '9';
        }
        if (!here) continue;
        for (size_t i = 0; i < now.size(); i++) letter(start + i) = now[i];
        return;
    }
}

// Up and down changes a digit, left and right goes to another one, with the stick or the D-pad. The game draws the letters from
// the text in the memory every time, so a number of the same length can be put over it.
void set_number(uint8_t* rdram, const recomp_context* ctx, uint32_t play) {
    static int held = 0, last = 0;
    int pressed = MEM_HU(0, at(play + play_pressed - 0xC)), x = MEM_B(0, at(play + play_pressed + 8)), y = MEM_B(0, at(play + play_pressed + 9));
    int way = (pressed & 0x800) || y > 40 ? 1 : (pressed & 0x400) || y < -40 ? 2 : (pressed & 0x200) || x < -40 ? 3 : (pressed & 0x100) || x > 40 ? 4 : 0;
    held = way != 0 && way == last ? held + 1 : 0;
    last = way;
    if (way == 0 || (held != 0 && (held < 8 || held % 3 != 0))) return;
    if (way >= 3) {
        digit = (digit + (way == 3 ? digits - 1 : 1)) % digits;
    } else {
        int worth = digit == 0 ? 100 : digit == 1 ? 10 : 1, now = number / worth % 10;
        number = std::min(number + ((now + (way == 1 ? 1 : 9)) % 10 - now) * worth, limit(rdram));
    }
    show_text(rdram, play, whole_text(rdram));
    show_digits(rdram, play);
    Call(rdram, ctx).args(0x4839, at(0x8011940C), 4, at(0x80119418)).stack(0x10, (int32_t)0x80119418).stack(0x14, (int32_t)0x80119424).run(play_sound);
}

// ---- the sign ----


// A run starts with the first room of a trial after Link was at home
bool run_starts(int scene) {
    static bool runs = false;
    bool trial = (scene >= 0x0C && scene <= 0x17) || scene == 0x1C || scene == 0x22 || (scene >= 0x2B && scene <= 0x2D) || (scene >= 0x3B && scene <= 0x47);
    bool home = scene == 0x0B || scene == 0x1D || scene == 0x23;
    bool starts = trial && !runs;
    if (trial || home) runs = trial;
    return starts;
}

void owe(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    static int frames = 0;
    Account a = load(rdram);
    bool starts = run_starts(MEM_H(0, at(play + play_scene)));
    bool free = word(rdram, play + play_message_mode) >> 24 == 0;
    if (a.debt == 0) {
        counted = -1;
        return;
    }
    if (starts) {
        a.runs = std::min(a.runs + 1, 0xFF);
        if (a.runs > 1) {
            a.debt = std::min(a.debt + ((a.lent > 0 ? a.lent : a.debt) + 9) / 10, most);
            ap::notify("Another tenth for the loan shark: you owe " + std::to_string(a.debt) + " Rupees", false);
        }
        store(rdram, a);
    }
    int now = wallet(rdram);
    if (a.owed >= cut_after && counted >= 0 && now > counted) {
        int cut = std::min((now - counted + 1) / 2, a.debt);
        a.debt -= cut;
        change_wallet(rdram, -cut);
        now -= cut;
        store(rdram, a);
        if (a.debt == 0) ap::notify("Your loan is paid back", false);
    }
    counted = now;
    if (!free || ++frames < frames_a_second) return;
    frames = 0;
    if (++a.owed > 0xFFF) a.owed -= bomb_every;
    store(rdram, a);
    if (a.owed == cut_after) ap::notify("The loan shark now takes half of the Rupees you find", false);
    if (a.owed >= bombs_after && (a.owed - bombs_after) % bomb_every == 0 && MEM_H(0, at(play + play_scene)) != scene_shop &&
        MEM_H(0, at(save_health)) > 16) {
        Vec to = vec(rdram, link + actor_pos) + facing(MEM_H(0, at(link + actor_yaw))) * 60 + Vec{ 0, 40, 0 };
        spawn(rdram, ctx, play, actor_bomb, to, 0, 0);
        ap::notify("A reminder from the loan shark: you owe " + std::to_string(a.debt) + " Rupees", false);
    }
}

} // namespace

uint32_t game::find_sign(uint8_t* rdram, uint32_t play, int params) {
    uint32_t actor = word(rdram, play + play_actors + category_props * 8 + 0x10);
    for (int i = 0; i < 300 && actor >= 0x80000000u; i++, actor = word(rdram, actor + actor_next)) {
        if (MEM_H(0, at(actor + actor_id)) == actor_sign && MEM_H(0, at(actor + sign_text)) == params >> 8) return actor;
    }
    return 0;
}

// One sign for somebody who's there, none for others
uint32_t game::keep_sign(uint8_t* rdram, const recomp_context* ctx, uint32_t play, int params, bool wanted, Vec where, int facing_to) {
    uint32_t sign = find_sign(rdram, play, params);
    if (!wanted) {
        if (sign != 0) Call(rdram, ctx).args(at(sign)).run(actor_kill);
        return 0;
    }
    if (sign == 0 && word(rdram, play + play_frame) > 2) sign = spawn(rdram, ctx, play, actor_sign, where, facing_to, params);
    if (sign == 0) return 0;
    MEM_H(0, at(sign + actor_text)) = text_unused;
    MEM_W(0, at(sign + actor_draw)) = 0;
    return sign;
}

bool game::asked(uint8_t* rdram, uint32_t play) { return word(rdram, play + play_message_mode) >> 24 != 0 && MEM_HU(0, at(play + play_text_id)) == text_unused; }

// The hack took B out of the buttons that answer (message_button)
static bool backs_out(uint8_t* rdram, uint32_t play) { return (MEM_HU(0, at(play + play_pressed)) & button_b) != 0; }

int game::chosen(uint8_t* rdram, const recomp_context* ctx, uint32_t play) {
    if ((int)Call(rdram, ctx).args(at(play + play_messages)).run(message_state) != choosing) return -1;
    if (backs_out(rdram, play)) return 1;
    if (Call(rdram, ctx).args(at(play)).run(message_button) == 0) return -1;
    return MEM_BU(0, at(play + play_choice));
}

void game::end_text(uint8_t* rdram, const recomp_context* ctx, uint32_t play) { Call(rdram, ctx).args(at(play)).run(message_close); }

void game::bank_frame(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    if (ut::loans_on) owe(rdram, ctx, play, link);
    if (MEM_H(0, at(play + play_scene)) != scene_shop) return;
    Vec me = vec(rdram, link + actor_pos);
    auto away = [&](Vec from) { return std::hypot(from.x - me.x, from.z - me.z); };
    bool open = asked(rdram, play);

    keep_sign(rdram, ctx, play, sign_banker, ut::bank_on, counter, yaw);
    if (ut::loans_on) {
        shark_stand(me);
        if (uint32_t sign = keep_sign(rdram, ctx, play, sign_shark, true, shark_place(), 0)) { // can be talked to from everywhere
            Vec at_me = me - shark_place();
            int turned = (int)std::lround(std::atan2(at_me.x, at_me.z) * 32768.0f / 3.14159265f);
            // over the crates too, Link can't get any closer from the front
            float far = std::hypot(at_me.x, at_me.z), out = far < 175 ? std::max(far - 45, 0.0f) / std::max(far, 1.0f) : 0;
            Vec stands = shark_place() + Vec{ at_me.x * out, far < 175 ? at_me.y : 0, at_me.z * out };
            write_real(rdram, sign + actor_pos, stands.x);
            write_real(rdram, sign + actor_pos + 4, stands.y);
            write_real(rdram, sign + actor_pos + 8, stands.z);
            MEM_H(0, at(sign + actor_yaw)) = (int16_t)turned;
        }
    } else {
        keep_sign(rdram, ctx, play, sign_shark, false, {}, 0);
    }

    if (!open) {
        talking = false;
        with_shark = ut::loans_on && (!ut::bank_on || away(shark_place()) < away(counter));
        page = with_shark ? Offer : Menu;
        start_number(rdram);
        return;
    }
    talking = true;
    if ((int)Call(rdram, ctx).args(at(play + play_messages)).run(message_state) != (asks_number() ? waiting : choosing)) return;
    if (backs_out(rdram, play)) {
        end_text(rdram, ctx, play);
        return;
    }
    if (asks_number()) set_number(rdram, ctx, play);
    if (Call(rdram, ctx).args(at(play)).run(message_button) == 0) return;
    choose_one(rdram, asks_number() ? number : MEM_BU(0, at(play + play_choice)));
    Call(rdram, ctx).args(at(play), text_unused).run(message_next);
}

// A text was loaded
extern "C" void ut_bank_text(uint8_t* rdram, uint32_t play) {
    hearts_text(rdram, play, MEM_HU(0, at(play + play_text_id)));
    bool rests = MEM_H(0, at(play + play_scene)) == scene_rest;
    if (!(rests ? ut::sleep_on.load() : ut::bank_on || ut::loans_on) || MEM_HU(0, at(play + play_text_id)) != text_unused) return;
    show_text(rdram, play, rests ? "It looks soft and warm.\1" + choose({ "Sleep", "Not now" }) + "\x02" : whole_text(rdram));
}

// The banker's own, with the picture of the purple rug that lies in the shop
static void draw_rug(uint8_t* rdram, uint32_t play) {
    constexpr uint32_t segments = 0x80151F08, rug_picture = 0x0301CF60; // sets up the drawing
    constexpr float wide = 52, deep = 34, up = 1.5f;
    uint32_t room = word(rdram, segments + 3 * 4);
    if (room == 0) return;
    List list(rdram, play, 0x2C0);
    if (!list.room(0x400)) return;
    uint32_t matrix = list.take(64), corners = list.take(4 * 16);
    write_matrix(rdram, matrix, Matrix{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, place });
    ut::name_matrix(matrix, 0x1B0, false);
    for (int i = 0; i < 4; i++) {
        bool right = i == 1 || i == 2, front = i >= 2;
        int16_t numbers[6] = { (int16_t)(right ? wide : -wide), (int16_t)std::lround(up), (int16_t)(front ? deep : -deep), 0, (int16_t)(front ? -16 : 2061), (int16_t)(right ? 1008 : -1045) };
        for (int n = 0; n < 6; n++) MEM_H(0, at(corners + i * 16 + n * 2)) = numbers[n];
        MEM_W(0, at(corners + i * 16 + 12)) = (int32_t)0xB4B8B6FF;
    }
    list.add(0xDB06000C, room);
    list.add(0xDA380003, matrix);
    list.add(0xDE000000, rug_picture);
    list.add(0x01004008, corners);
    list.add(0x06000402, 0x00000604);
    list.add(0xE7000000, 0);
    list.done();
}

void game::bank_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play) {
    static Person banker{ 0x111, 0xF0, 0xC5, 0x3100, 0x190, 0x32500000, 0x32500000, 0x5528 };
    static int step = 0;
    bool here = ut::bank_on && MEM_H(0, at(play + play_scene)) == scene_shop;
    if (here) step++;
    if (here) draw_rug(rdram, play);
    draw_person(rdram, ctx, play, banker, here, place, yaw, step);
}
