#include "ComputerCard.h"
#include "pico/multicore.h"
#include "tusb.h"
#include "fugue_core.h"
#include <cstdlib>

// Fugue for Workshop Computer
// Two-channel harmonic deviation sequencer with WebMIDI configuration.
//
// Hardware controls:
//   Main knob:    Sequence length (1-8 steps)
//   X knob:       Wander for voice A
//   Y knob:       Wander for voice B
//   Switch Down:  Momentary — regenerate random sequence
//   Switch Up:    Latched — octave shift (+1 octave on both outputs)
//   Pulse In 1:   Clock for voice A
//   Pulse In 2:   Clock for voice B (cascades from A when unpatched)
//   CV In 1/2:    Wander offset for voice A/B
//   CV Out 1/2:   1V/oct pitch
//   Pulse Out 1/2: Gate
//
// Web-configurable (via USB MIDI SysEx):
//   Root note, scale, fader range, harmonic lock, slew,
//   gate patterns, sequence seed, audio input assignments

static constexpr float SAMPLE_RATE = 48000.0f;
static constexpr float SAMPLE_TIME = 1.0f / SAMPLE_RATE;
static constexpr float VOLTS_TO_CV = 2048.0f / 6.0f;

// ---- SysEx Message IDs -----------------------------------------------------

static constexpr uint8_t MSG_CONFIG_SET     = 0x01;
static constexpr uint8_t MSG_CONFIG_DUMP    = 0x02;
static constexpr uint8_t MSG_CONFIG_REQUEST = 0x03;
static constexpr uint8_t MSG_IFACE_VERSION  = 0x04;
static constexpr uint8_t MSG_FW_VERSION     = 0x05;
static constexpr uint8_t MSG_LIVE_STATE     = 0x10;

static constexpr uint8_t FW_VERSION_MAJOR = 0;
static constexpr uint8_t FW_VERSION_MINOR = 2;
static constexpr uint8_t FW_VERSION_PATCH = 0;

// ---- Config struct (cross-core, all fields 7-bit safe) ----------------------

struct FugueConfig {
	volatile uint8_t rootNote      = 0;    // 0-11 (C..B)
	volatile uint8_t scaleIndex    = 10;   // 0-11 (default: Penta Minor)
	volatile uint8_t faderRange    = 0;    // 0=1V, 1=2V, 2=5V
	volatile uint8_t harmonicLock  = 1;    // 0=off, 1=on
	volatile uint8_t slew          = 0;    // 0-127 -> 0.0-1.0
	volatile uint8_t gatePatternA  = 0x7F;
	volatile uint8_t gatePatternB  = 0x7F;
	volatile uint8_t sequenceSeed  = 0;    // 0=use switch, 1-127=fixed seed
	volatile uint8_t gateHighBitsA = 1;    // bit 0 = step 7 for voice A
	volatile uint8_t gateHighBitsB = 1;    // bit 0 = step 7 for voice B
	volatile uint8_t audioIn1Mode  = 0;    // 0=Reset, 1=Randomize, 2=Slew, 3=FaderRange
	volatile uint8_t audioIn2Mode  = 1;
};

// ---- WebInterfaceComputerCard base class ------------------------------------
// Manages Core 1 for USB MIDI SysEx. Core 1 launched from first ProcessSample
// (not constructor) because ThisPtr() is null until Run() is called.

class WebInterfaceComputerCard : public ComputerCard
{
public:
	void launchCore1IfNeeded()
	{
		if (!core1Launched) {
			core1Launched = true;
			multicore_launch_core1(core1Entry);
		}
	}

	void SendSysEx(uint8_t *data, uint32_t size)
	{
		uint8_t header[] = {0xF0, MIDI_MFR_ID};
		uint8_t footer[] = {0xF7};
		MIDIWriteBlocking(0, header, 2);
		MIDIWriteBlocking(0, data, size);
		MIDIWriteBlocking(0, footer, 1);
	}

	virtual void MIDICore() {}
	virtual void ProcessIncomingSysEx(uint8_t *, uint32_t) {}

private:
	static constexpr uint8_t MIDI_MFR_ID = 0x7D;
	static constexpr unsigned SYSEX_BUF_SIZE = 512;
	static constexpr unsigned RX_BUF_SIZE = 64;
	bool core1Launched = false;

	static void core1Entry()
	{
		((WebInterfaceComputerCard *)ThisPtr())->usbCore();
	}

	void MIDIWriteBlocking(uint8_t cable, uint8_t const *data, uint32_t size)
	{
		uint32_t sent = 0;
		while (sent < size) {
			uint32_t n = tud_midi_stream_write(cable, data + sent, size - sent);
			sent += n;
			if (!n) tud_task();
		}
	}

	void usbCore()
	{
		uint8_t *sxBuf = (uint8_t *)malloc(SYSEX_BUF_SIZE);
		uint8_t *rxBuf = (uint8_t *)malloc(RX_BUF_SIZE);
		bool sxActive = false;
		unsigned sxLen = 0;

		tusb_init();

		while (1) {
			tud_task();
			while (tud_midi_available()) {
				uint32_t n = tud_midi_stream_read(rxBuf, RX_BUF_SIZE);
				for (uint32_t i = 0; i < n; i++) {
					uint8_t b = rxBuf[i];
					if (!sxActive) {
						if (b == 0xF0) { sxActive = true; sxLen = 0; sxBuf[sxLen++] = b; }
					} else {
						if (sxLen < SYSEX_BUF_SIZE) sxBuf[sxLen++] = b;
						if (b == 0xF7) {
							if (sxBuf[1] == MIDI_MFR_ID)
								ProcessIncomingSysEx(sxBuf + 2, sxLen - 3);
							sxActive = false;
							sxLen = 0;
						}
					}
				}
			}
			MIDICore();
		}
	}
};

// ---- FugueCard --------------------------------------------------------------

class FugueCard : public WebInterfaceComputerCard
{
public:
	FugueEngine engine;
	FugueConfig config;

	uint64_t cardSeed = 0;
	uint32_t sampleCounter = 0;
	uint32_t sequenceCounter = 0;
	int prevStepCount = -1;
	bool pulse2Independent = false;
	volatile bool configDirty = false;

	// MIDICore state — rate limited to ~10Hz to avoid USB bus contention
	int32_t lastReportedKnobs[3] = {-1, -1, -1};
	int lastReportedSwitch = -1;
	uint32_t midiCoreCounter = 0;

	FugueCard() { engine.init(); }

	// ---- Apply web config to engine (called on Core 0 when configDirty) -----

	void applyConfig()
	{
		engine.rootNote = config.rootNote;
		engine.scaleIndex = config.scaleIndex;

		switch (config.faderRange) {
			case 1:  engine.faderRangeVolts = 2.0f; break;
			case 2:  engine.faderRangeVolts = 5.0f; break;
			default: engine.faderRangeVolts = 1.0f; break;
		}

		engine.harmonicLock = (config.harmonicLock != 0);
		engine.slewPercent = (float)config.slew / 127.0f;

		for (int step = 0; step < FUGUE_NUM_STEPS; step++) {
			bool gA, gB;
			if (step < 7) {
				gA = (config.gatePatternA >> step) & 1;
				gB = (config.gatePatternB >> step) & 1;
			} else {
				gA = config.gateHighBitsA & 1;
				gB = config.gateHighBitsB & 1;
			}
			engine.gateToggles[step * FUGUE_NUM_VOICES + 0] = gA;
			engine.gateToggles[step * FUGUE_NUM_VOICES + 1] = gB;
		}
	}

	// ---- SysEx handlers (run on Core 1) -------------------------------------

	void sendConfigDump()
	{
		uint8_t msg[] = {
			MSG_CONFIG_DUMP,
			config.rootNote, config.scaleIndex, config.faderRange,
			config.harmonicLock, config.slew,
			config.gatePatternA, config.gatePatternB, config.sequenceSeed,
			config.gateHighBitsA, config.gateHighBitsB,
			config.audioIn1Mode, config.audioIn2Mode
		};
		SendSysEx(msg, sizeof(msg));
	}

	void MIDICore() override
	{
		// Rate limit live state to ~10Hz to avoid USB bus contention
		// with Core 0's audio DMA. This is a config tool, not a live controller.
		midiCoreCounter++;
		if (midiCoreCounter < 5000) return;
		midiCoreCounter = 0;

		int32_t knobs[3] = { KnobVal(Knob::Main), KnobVal(Knob::X), KnobVal(Knob::Y) };
		int sw = SwitchVal();

		bool changed = (sw != lastReportedSwitch);
		for (int i = 0; i < 3; i++)
			if (knobs[i] != lastReportedKnobs[i]) changed = true;

		if (changed) {
			for (int i = 0; i < 3; i++) lastReportedKnobs[i] = knobs[i];
			lastReportedSwitch = sw;
			uint8_t msg[] = {
				MSG_LIVE_STATE,
				(uint8_t)(knobs[0] >> 5), (uint8_t)(knobs[0] & 0x1F),
				(uint8_t)(knobs[1] >> 5), (uint8_t)(knobs[1] & 0x1F),
				(uint8_t)(knobs[2] >> 5), (uint8_t)(knobs[2] & 0x1F),
				(uint8_t)sw
			};
			SendSysEx(msg, sizeof(msg));
		}
	}

	void ProcessIncomingSysEx(uint8_t *data, uint32_t size) override
	{
		if (data[0] == MSG_CONFIG_SET && size >= 9) {
			config.rootNote     = data[1] & 0x7F;
			config.scaleIndex   = data[2] & 0x7F;
			config.faderRange   = data[3] & 0x7F;
			config.harmonicLock = data[4] & 0x7F;
			config.slew         = data[5] & 0x7F;
			config.gatePatternA = data[6] & 0x7F;
			config.gatePatternB = data[7] & 0x7F;
			config.sequenceSeed = data[8] & 0x7F;
			if (size >= 11) {
				config.gateHighBitsA = data[9] & 0x7F;
				config.gateHighBitsB = data[10] & 0x7F;
			}
			if (size >= 13) {
				config.audioIn1Mode = data[11] & 0x7F;
				config.audioIn2Mode = data[12] & 0x7F;
			}
			configDirty = true;
		}
		else if (data[0] == MSG_CONFIG_REQUEST) {
			sendConfigDump();
		}
		else if (data[0] == MSG_IFACE_VERSION && size >= 4) {
			uint8_t msg[] = {MSG_FW_VERSION, FW_VERSION_MAJOR, FW_VERSION_MINOR, FW_VERSION_PATCH};
			SendSysEx(msg, sizeof(msg));
			sendConfigDump();
		}
	}

	// ---- ProcessSample (Core 0 at 48kHz) ------------------------------------
	// This is the proven-stable control logic. Only addition: Core 1 launch
	// at init, and configDirty check to apply web settings.

	void ProcessSample() override
	{
		// ---- One-time init ----
		if (sampleCounter == 0) {
			launchCore1IfNeeded();
			cardSeed = UniqueCardID();
			if (cardSeed == 0) cardSeed = 123456789u;
			sequenceCounter = 1;
			uint32_t seed = (uint32_t)(cardSeed ^ (sequenceCounter * 2654435761u));
			engine.generateSequence(seed);
			applyConfig();
		}
		sampleCounter++;

		// ---- Apply web config if changed ----
		if (configDirty) {
			configDirty = false;
			applyConfig();
		}

		// ---- Switch ----
		int sw = SwitchVal();
		if (SwitchChanged() && sw == Switch::Down) {
			sequenceCounter++;
			uint32_t seed = (uint32_t)(cardSeed ^ (sequenceCounter * 2654435761u));
			engine.generateSequence(seed);
			engine.reset();
		}
		bool octaveShift = (sw == Switch::Up);

		// ---- Normalize knob to 0.0-1.0 ----
		// Hardware knobs read ~1200 at full CCW, ~2600 at full CW.
		// Dead zones at both ends ensure clean 0.0 and 1.0.
		auto normKnob = [](int raw) -> float {
			constexpr int LO = 1250;
			constexpr int HI = 2550;
			if (raw <= LO) return 0.0f;
			if (raw >= HI) return 1.0f;
			return (float)(raw - LO) / (float)(HI - LO);
		};

		// ---- Main knob: sequence length (1-8) ----
		float mainN = normKnob(KnobVal(Knob::Main));
		int steps = (int)(mainN * 7.99f) + 1;
		if (steps > 8) steps = 8;
		if (steps < 1) steps = 1;

		engine.numSteps = steps;

		if (steps != prevStepCount) {
			if (prevStepCount > 0 && steps < prevStepCount) {
				for (int v = 0; v < FUGUE_NUM_VOICES; v++) {
					if (engine.voices[v].currentStep >= steps)
						engine.voices[v].currentStep = 0;
				}
			}
			prevStepCount = steps;
		}

		// ---- Wander (X/Y knobs + CV) ----
		float wanderA = normKnob(KnobVal(Knob::X));
		float wanderB = normKnob(KnobVal(Knob::Y));

		if (Connected(Input::CV1)) wanderA += (float)CVIn1() / 2048.0f;
		if (Connected(Input::CV2)) wanderB += (float)CVIn2() / 2048.0f;
		engine.voiceWander[0] = std::clamp(wanderA, 0.0f, 1.0f);
		engine.voiceWander[1] = std::clamp(wanderB, 0.0f, 1.0f);

		// ---- Clock ----
		bool pulse2Rising = PulseIn2RisingEdge();
		if (pulse2Rising) pulse2Independent = true;

		if (PulseIn1RisingEdge()) {
			engine.onClockRisingEdge(0);
			if (!pulse2Independent) engine.onClockRisingEdge(1);
		}
		if (pulse2Independent && pulse2Rising) engine.onClockRisingEdge(1);

		bool clockAHigh = PulseIn1();
		engine.voices[0].clockHigh = clockAHigh;
		engine.voices[1].clockHigh = pulse2Independent ? PulseIn2() : clockAHigh;

		// ---- Slew ----
		engine.processSample(SAMPLE_TIME);

		// ---- CV Output ----
		float cvA = engine.getVoiceCV(0);
		float cvB = engine.getVoiceCV(1);
		if (octaveShift) { cvA += 1.0f; cvB += 1.0f; }
		CVOut1((int16_t)std::clamp(cvA * VOLTS_TO_CV, -2048.0f, 2047.0f));
		CVOut2((int16_t)std::clamp(cvB * VOLTS_TO_CV, -2048.0f, 2047.0f));

		// ---- Gate Output ----
		PulseOut1(engine.getVoiceGate(0));
		PulseOut2(engine.getVoiceGate(1));

		// ---- LEDs ----
		for (int v = 0; v < FUGUE_NUM_VOICES; v++) {
			int step = engine.voices[v].currentStep;
			int col = v;
			int activeLed = (step < 3) ? 0 : (step < 6) ? 2 : 4;
			for (int row = 0; row < 6; row += 2) {
				if (row == activeLed)
					LedBrightness(col + row, 4095);
				else
					LedOff(col + row);
			}
		}
	}
};

int main()
{
	FugueCard card;
	card.EnableNormalisationProbe();
	card.Run();
}
