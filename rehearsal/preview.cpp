#include "adlmidi.h"
#include "wopl_file.h"

#include <cstdio>
#include <fstream>
#include <memory>
#include <vector>

static void put_voice(WOPLBank &bank, int program, int transpose) {
    WOPLInstrument &v = bank.ins[program];
    v.inst_flags = WOPL_Ins_2op;
    v.note_offset1 = transpose;
}

static bool print_voice(ADL_MIDIPlayer *player, int program, int reference) {
    ADL_BankId id{0, 2, 7};
    ADL_Bank bank;
    ADL_Instrument voice{};
    if (adl_getBank(player, &id, 0, &bank) ||
        adl_getInstrument(player, &bank, program, &voice))
        return false;
    std::printf("2:7 program %d audible=%d transpose=%d (arrangement reference audible=1 transpose=%d)\n",
                program, (voice.inst_flags & WOPL_Ins_IsBlank) == 0, voice.note_offset1, reference);
    return true;
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    std::unique_ptr<WOPLFile, decltype(&WOPL_Free)> bank(WOPL_Init(2, 1), WOPL_Free);
    if (!bank)
        return 2;
    for (int i = 0; i != 2; ++i) {
        bank->banks_melodic[i].bank_midi_msb = 2;
        bank->banks_melodic[i].bank_midi_lsb = 7;
        for (WOPLInstrument &v : bank->banks_melodic[i].ins)
            v.inst_flags = WOPL_Ins_IsBlank;
    }
    put_voice(bank->banks_melodic[0], 5, 12);
    put_voice(bank->banks_melodic[0], 23, -5);
    put_voice(bank->banks_melodic[1], 23, 2);
    std::vector<char> bytes(WOPL_CalculateBankFileSize(bank.get(), 3));
    if (WOPL_SaveBankToMem(bank.get(), bytes.data(), bytes.size(), 3, 0))
        return 2;
    std::ofstream out(argv[1], std::ios::binary);
    out.write(bytes.data(), bytes.size());
    out.close();
    std::unique_ptr<ADL_MIDIPlayer, decltype(&adl_close)> player(adl_init(44100), adl_close);
    if (!player || adl_openBankFile(player.get(), argv[1]))
        return 2;
    return print_voice(player.get(), 5, 12) && print_voice(player.get(), 23, 2) ? 0 : 2;
}
