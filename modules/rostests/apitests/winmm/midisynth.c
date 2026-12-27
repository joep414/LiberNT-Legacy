/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The software synthesizer as a MIDI output device, alone and behind the MIDI mapper
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <mmsystem.h>
#include <mmreg.h>

static volatile LONG Opened, Closed, Done, Positions;
static HANDLE DoneEvent;

static void CALLBACK MidiCallback(HMIDIOUT Midi, UINT Message, DWORD_PTR Instance, DWORD_PTR Param1, DWORD_PTR Param2)
{
    if (Message == MOM_OPEN)
        InterlockedIncrement(&Opened);
    else if (Message == MOM_CLOSE)
        InterlockedIncrement(&Closed);
    else if (Message == MOM_POSITIONCB)
        InterlockedIncrement(&Positions);
    else if (Message == MOM_DONE)
    {
        InterlockedIncrement(&Done);
        SetEvent(DoneEvent);
    }
}

static MMRESULT OpenOutput(HMIDIOUT *Midi, UINT Id)
{
    return midiOutOpen(Midi, Id, (DWORD_PTR)MidiCallback, 0, CALLBACK_FUNCTION);
}

static UINT FindSynth(MIDIOUTCAPSW *Caps)
{
    UINT i, Count = midiOutGetNumDevs();

    for (i = 0; i < Count; i++)
    {
        if (midiOutGetDevCapsW(i, Caps, sizeof(*Caps)) == MMSYSERR_NOERROR && Caps->wTechnology == MOD_SWSYNTH)
            return i;
    }
    return MIDI_MAPPER;
}

static void TestCaps(const MIDIOUTCAPSW *Caps)
{
    MIDIOUTCAPSW Mapper;

    ok_int(Caps->wMid, MM_MICROSOFT);
    ok_int(Caps->wPid, MM_MSFT_GENERIC_MIDISYNTH);
    ok_int(Caps->vDriverVersion, 0x100);
    ok_int(Caps->wVoices, 32);
    ok_int(Caps->wNotes, 32);
    ok_int(Caps->wChannelMask, 0xFFFF);
    ok_long(Caps->dwSupport, MIDICAPS_VOLUME);
    ok_wstr(Caps->szPname, L"Microsoft GS Wavetable Synth");

    ok_int(midiOutGetDevCapsW(MIDI_MAPPER, &Mapper, sizeof(Mapper)), MMSYSERR_NOERROR);
    ok_int(Mapper.wTechnology, MOD_MAPPER);
    ok_int(Mapper.wChannelMask, 0xFFFF);
    ok_long(Mapper.dwSupport, MIDICAPS_VOLUME | MIDICAPS_STREAM);
}

static void TestMessages(HMIDIOUT Midi)
{
    static BYTE GmReset[] = {0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7};
    MIDIHDR Header;
    LONG Before;

    ok_int(midiOutShortMsg(Midi, 0x000005C0), MMSYSERR_NOERROR);
    ok_int(midiOutShortMsg(Midi, 0x00403C90), MMSYSERR_NOERROR);
    ok_int(midiOutShortMsg(Midi, 0x0000403E), MMSYSERR_NOERROR);
    ok_int(midiOutShortMsg(Midi, 0x000000F8), MMSYSERR_NOERROR);

    ZeroMemory(&Header, sizeof(Header));
    Header.lpData = (LPSTR)GmReset;
    Header.dwBufferLength = sizeof(GmReset);
    ok_int(midiOutLongMsg(Midi, &Header, sizeof(Header)), MIDIERR_UNPREPARED);
    ok_int(midiOutPrepareHeader(Midi, &Header, sizeof(Header)), MMSYSERR_NOERROR);
    Before = Done;
    ResetEvent(DoneEvent);
    ok_int(midiOutLongMsg(Midi, &Header, sizeof(Header)), MMSYSERR_NOERROR);
    WaitForSingleObject(DoneEvent, INFINITE);
    ok_long(Done, Before + 1);
    ok_long(Header.dwFlags & (MHDR_DONE | MHDR_PREPARED | MHDR_INQUEUE), MHDR_DONE | MHDR_PREPARED);
    ok_int(midiOutUnprepareHeader(Midi, &Header, sizeof(Header)), MMSYSERR_NOERROR);
    ok_int(midiOutReset(Midi), MMSYSERR_NOERROR);
}

/* A game may end every note of every channel at once */
static void TestBurst(HMIDIOUT Midi)
{
    UINT Channel, Key, Pass, Refused = 0;

    for (Pass = 0; Pass < 4; Pass++)
        for (Channel = 0; Channel < 16; Channel++)
            for (Key = 0; Key < 128; Key++)
                Refused += midiOutShortMsg(Midi, 0x80 | Channel | (Key << 8)) != MMSYSERR_NOERROR;
    ok_int(Refused, 0);
}

static void TestSynth(UINT Id)
{
    HMIDIOUT Midi, Second;
    DWORD Volume;

    Volume = 0xDEADBEEF;
    ok_int(midiOutGetVolume((HMIDIOUT)(UINT_PTR)Id, &Volume), MMSYSERR_NODRIVER);
    ok_int(midiOutSetVolume((HMIDIOUT)(UINT_PTR)Id, 0x40004000), MMSYSERR_NODRIVER);

    Opened = Closed = 0;
    ok_int(OpenOutput(&Midi, Id), MMSYSERR_NOERROR);
    ok_long(Opened, 1);
    ok_int(OpenOutput(&Second, Id), MMSYSERR_ALLOCATED);
    ok_int(OpenOutput(&Second, MIDI_MAPPER), MMSYSERR_ALLOCATED);
    ok_long(Opened, 1);

    ok_int(midiOutGetVolume(Midi, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0xFFFFFFFF);
    ok_int(midiOutSetVolume(Midi, 0x80004000), MMSYSERR_NOERROR);
    ok_int(midiOutGetVolume(Midi, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0x40004000);
    ok_int(midiOutSetVolume((HMIDIOUT)(UINT_PTR)Id, 0x12345678), MMSYSERR_NOERROR);
    ok_int(midiOutGetVolume((HMIDIOUT)(UINT_PTR)Id, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0x56785678);
    ok_int(midiOutGetVolume(Midi, NULL), MMSYSERR_INVALPARAM);

    TestMessages(Midi);
    TestBurst(Midi);
    ok_int(midiOutGetVolume(Midi, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0x56785678);
    ok_int(midiOutClose(Midi), MMSYSERR_NOERROR);
    ok_long(Closed, 1);
    ok_int(midiOutGetVolume((HMIDIOUT)(UINT_PTR)Id, &Volume), MMSYSERR_NODRIVER);

    ok_int(OpenOutput(&Midi, Id), MMSYSERR_NOERROR);
    ok_int(midiOutGetVolume(Midi, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0x56785678);
    ok_int(midiOutSetVolume(Midi, 0xFFFFFFFF), MMSYSERR_NOERROR);
    ok_int(midiOutClose(Midi), MMSYSERR_NOERROR);
}

static void TestMapper(UINT Id)
{
    HMIDIOUT Midi, Second;
    DWORD Volume;

    Opened = Closed = 0;
    ok_int(OpenOutput(&Midi, MIDI_MAPPER), MMSYSERR_NOERROR);
    ok_long(Opened, 1);
    ok_int(OpenOutput(&Second, MIDI_MAPPER), MMSYSERR_ALLOCATED);
    ok_int(OpenOutput(&Second, Id), MMSYSERR_ALLOCATED);

    ok_int(midiOutGetVolume(Midi, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0xFFFFFFFF);
    ok_int(midiOutSetVolume(Midi, 0x80004000), MMSYSERR_NOERROR);
    ok_int(midiOutGetVolume(Midi, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0x80004000);
    ok_int(midiOutGetVolume((HMIDIOUT)(UINT_PTR)Id, &Volume), MMSYSERR_NOERROR);
    ok_hex(Volume, 0x40004000);
    ok_int(midiOutSetVolume(Midi, 0xFFFFFFFF), MMSYSERR_NOERROR);

    TestMessages(Midi);
    ok_int(midiOutClose(Midi), MMSYSERR_NOERROR);
    ok_long(Closed, 1);

    /* A device that was in use is available again */
    ok_int(OpenOutput(&Midi, Id), MMSYSERR_NOERROR);
    ok_int(midiOutClose(Midi), MMSYSERR_NOERROR);
    ok_int(OpenOutput(&Midi, MIDI_MAPPER), MMSYSERR_NOERROR);
    ok_int(midiOutClose(Midi), MMSYSERR_NOERROR);
}

static void TestStream(UINT Id)
{
    static DWORD Events[] =
    {
        0, 0, ((DWORD)MEVT_TEMPO << 24) | 100000,
        0, 0, 0x00000BC0,
        0, 0, 0x00643C90,
        24, 0, MEVT_F_CALLBACK | 0x00003C90,
    };
    MIDIPROPTIMEDIV Division = {sizeof(Division), 96};
    HMIDISTRM Stream;
    MIDIHDR Header;

    ok_int(midiStreamOpen(&Stream, &Id, 1, (DWORD_PTR)MidiCallback, 0, CALLBACK_FUNCTION), MMSYSERR_NOERROR);
    ok_int(midiStreamProperty(Stream, (LPBYTE)&Division, MIDIPROP_SET | MIDIPROP_TIMEDIV), MMSYSERR_NOERROR);
    ZeroMemory(&Header, sizeof(Header));
    Header.lpData = (LPSTR)Events;
    Header.dwBufferLength = Header.dwBytesRecorded = sizeof(Events);
    ok_int(midiOutPrepareHeader((HMIDIOUT)Stream, &Header, sizeof(Header)), MMSYSERR_NOERROR);
    Positions = Done = 0;
    ResetEvent(DoneEvent);
    ok_int(midiStreamOut(Stream, &Header, sizeof(Header)), MMSYSERR_NOERROR);
    ok_int(midiStreamRestart(Stream), MMSYSERR_NOERROR);
    WaitForSingleObject(DoneEvent, INFINITE);
    ok_long(Positions, 1);
    ok_long(Done, 1);
    ok_int(midiOutUnprepareHeader((HMIDIOUT)Stream, &Header, sizeof(Header)), MMSYSERR_NOERROR);
    ok_int(midiStreamStop(Stream), MMSYSERR_NOERROR);
    ok_int(midiStreamClose(Stream), MMSYSERR_NOERROR);
}

START_TEST(midisynth)
{
    MIDIOUTCAPSW Caps;
    UINT Id = FindSynth(&Caps);

    ok(Id != MIDI_MAPPER, "There is no software synthesizer\n");
    if (Id == MIDI_MAPPER)
        return;
    DoneEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    TestCaps(&Caps);
    TestSynth(Id);
    TestMapper(Id);
    TestStream(Id);
    CloseHandle(DoneEvent);
}
