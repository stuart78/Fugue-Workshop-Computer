#pragma once

// Fugue DSP Core
// Standalone harmonic deviation sequencer engine, no platform dependencies.
// Ported from the VCV Rack SignalFunctionSet Fugue module.

#include <cmath>
#include <cstdint>
#include <algorithm>

// ---- Scale Tables -----------------------------------------------------------

struct ScaleInfo {
	const int* intervals;
	int size;
};

static const int SCALE_MAJOR[]        = {0, 2, 4, 5, 7, 9, 11};
static const int SCALE_NAT_MINOR[]    = {0, 2, 3, 5, 7, 8, 10};
static const int SCALE_HARM_MINOR[]   = {0, 2, 3, 5, 7, 8, 11};
static const int SCALE_MELO_MINOR[]   = {0, 2, 3, 5, 7, 9, 11};
static const int SCALE_DORIAN[]       = {0, 2, 3, 5, 7, 9, 10};
static const int SCALE_PHRYGIAN[]     = {0, 1, 3, 5, 7, 8, 10};
static const int SCALE_LYDIAN[]       = {0, 2, 4, 6, 7, 9, 11};
static const int SCALE_MIXOLYDIAN[]   = {0, 2, 4, 5, 7, 9, 10};
static const int SCALE_LOCRIAN[]      = {0, 1, 3, 5, 6, 8, 10};
static const int SCALE_PENTA_MAJ[]    = {0, 2, 4, 7, 9};
static const int SCALE_PENTA_MIN[]    = {0, 3, 5, 7, 10};
static const int SCALE_CHROMATIC[]    = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

static const ScaleInfo SCALES[] = {
	{SCALE_MAJOR,      7},
	{SCALE_NAT_MINOR,  7},
	{SCALE_HARM_MINOR, 7},
	{SCALE_MELO_MINOR, 7},
	{SCALE_DORIAN,     7},
	{SCALE_PHRYGIAN,   7},
	{SCALE_LYDIAN,     7},
	{SCALE_MIXOLYDIAN, 7},
	{SCALE_LOCRIAN,    7},
	{SCALE_PENTA_MAJ,  5},
	{SCALE_PENTA_MIN,  5},
	{SCALE_CHROMATIC, 12},
};

static constexpr int NUM_SCALES = 12;
static constexpr int CHROMATIC_SCALE_INDEX = 11;

static constexpr int FUGUE_NUM_STEPS  = 8;
static constexpr int FUGUE_NUM_VOICES = 2;

// ---- Harmonic Deviation Tier Tables -----------------------------------------

struct DeviationTier {
	int offsets[6];
	int count;
};

static const DeviationTier DIATONIC_TIERS[] = {
	{{0},          1},  // Tier 0: Unison
	{{2, 4},       2},  // Tier 1: 3rd, 5th (chord tones)
	{{6, 1, 3},    3},  // Tier 2: 7th, 9th, 11th (extensions)
	{{5},          1},  // Tier 3: 6th (remaining)
};
static constexpr int NUM_DIATONIC_TIERS = 4;

static const DeviationTier PENTATONIC_TIERS[] = {
	{{0},          1},  // Tier 0: Unison
	{{1, 2},       2},  // Tier 1: 2nd, 3rd degree
	{{3, 4},       2},  // Tier 2: 4th, 5th degree
};
static constexpr int NUM_PENTATONIC_TIERS = 3;

// Chromatic tiers: intervals in semitones
static const int CHROM_TIER_0[] = {0};
static const int CHROM_TIER_1[] = {7, 5};
static const int CHROM_TIER_2[] = {4, 3, 9, 8};
static const int CHROM_TIER_3[] = {2, 10};
static const int CHROM_TIER_4[] = {1, 11, 6};

struct ChromTierInfo {
	const int* intervals;
	int count;
};

static const ChromTierInfo CHROM_TIERS[] = {
	{CHROM_TIER_0, 1},
	{CHROM_TIER_1, 2},
	{CHROM_TIER_2, 4},
	{CHROM_TIER_3, 2},
	{CHROM_TIER_4, 3},
};

// ---- RNG --------------------------------------------------------------------

static inline uint32_t xorshift32(uint32_t& state) {
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return state;
}

static inline float randFloat(uint32_t& state) {
	return (float)(xorshift32(state) & 0x7FFFFFFF) / (float)0x7FFFFFFF;
}

// ---- Interval Consonance Scoring --------------------------------------------

static inline float intervalConsonance(int semitones) {
	semitones = ((semitones % 12) + 12) % 12;
	static const float scores[] = {
		1.0f,   // 0: Unison
		0.1f,   // 1: m2
		0.3f,   // 2: M2
		0.65f,  // 3: m3
		0.7f,   // 4: M3
		0.85f,  // 5: P4
		0.15f,  // 6: tritone
		0.9f,   // 7: P5
		0.55f,  // 8: m6
		0.6f,   // 9: M6
		0.25f,  // 10: m7
		0.1f,   // 11: M7
	};
	return scores[semitones];
}

// ---- Fugue Sequencer Engine -------------------------------------------------

struct FugueEngine {

	// Configuration (defaults: C minor pentatonic, 1 octave, harmonic lock on)
	int   rootNote       = 0;       // 0=C .. 11=B
	int   scaleIndex     = 10;      // Index into SCALES[] (10 = Penta Minor)
	float faderRangeVolts = 1.0f;   // 1V = 1 octave
	bool  harmonicLock   = true;

	// Sequence
	float faderValues[FUGUE_NUM_STEPS] = {};
	bool  gateToggles[FUGUE_NUM_STEPS * FUGUE_NUM_VOICES] = {};

	// Per-voice state
	struct VoiceState {
		int      currentStep    = 0;
		uint32_t stepCounter    = 0;
		float    clockPeriod    = 0.5f;   // estimated seconds between clocks
		float    clockTimer     = 0.0f;
		bool     clockHigh      = false;
		float    currentVoltage = 0.0f;
		float    targetVoltage  = 0.0f;
		float    slewRate       = 0.0f;
	};

	VoiceState voices[FUGUE_NUM_VOICES];
	int numSteps = 8;
	float slewPercent = 0.0f;

	// ---- Initialization -----------------------------------------------------

	void init() {
		for (int i = 0; i < FUGUE_NUM_STEPS * FUGUE_NUM_VOICES; i++) {
			gateToggles[i] = true;  // All gates on by default
		}
	}

	// Generate a random sequence from a seed
	void generateSequence(uint32_t seed) {
		if (seed == 0) seed = 1;
		for (int i = 0; i < FUGUE_NUM_STEPS; i++) {
			faderValues[i] = randFloat(seed);
		}
	}

	// ---- Scale Quantization -------------------------------------------------

	float faderToVoltage(float faderValue, int root, int scaleIdx, float faderRange) {
		float rawVoltage = faderValue * faderRange;
		const ScaleInfo& scale = SCALES[scaleIdx];

		float bestVoltage = 0.0f;
		float bestDist = 999.0f;

		int maxSemitones = (int)(faderRange * 12.0f) + 12;
		int maxOctaves = maxSemitones / 12 + 2;

		for (int oct = 0; oct <= maxOctaves; oct++) {
			for (int d = 0; d < scale.size; d++) {
				int semitone = oct * 12 + scale.intervals[d];
				float noteVoltage = (float)semitone / 12.0f;

				if (noteVoltage > faderRange + 0.05f) break;
				if (noteVoltage < -0.05f) continue;

				float dist = std::abs(noteVoltage - rawVoltage);
				if (dist < bestDist) {
					bestDist = dist;
					bestVoltage = noteVoltage;
				}
			}
		}

		return bestVoltage + (float)root / 12.0f;
	}

	// ---- Harmonic Deviation -------------------------------------------------

	float selectDeviationNote(float baseVoltage, float stability, int root,
	                          int scaleIdx, float faderRange, uint32_t seed) {
		uint32_t rng = seed;

		if (stability >= 0.999f) return baseVoltage;

		float tierRoll = randFloat(rng);

		if (scaleIdx == CHROMATIC_SCALE_INDEX) {
			float p0 = stability + (1.0f - stability) * 0.05f;
			float p1 = p0 + (1.0f - stability) * 0.15f;
			float p2 = p1 + (1.0f - stability) * 0.35f;
			float p3 = p2 + (1.0f - stability) * 0.30f;

			int selectedTier;
			if      (tierRoll < p0) selectedTier = 0;
			else if (tierRoll < p1) selectedTier = 1;
			else if (tierRoll < p2) selectedTier = 2;
			else if (tierRoll < p3) selectedTier = 3;
			else                    selectedTier = 4;

			const ChromTierInfo& tier = CHROM_TIERS[selectedTier];
			int idx = (int)(randFloat(rng) * tier.count) % tier.count;
			int semiOffset = tier.intervals[idx];

			if (randFloat(rng) < 0.5f) semiOffset = -semiOffset;

			float dev = baseVoltage + (float)semiOffset / 12.0f;
			return std::clamp(dev, baseVoltage - faderRange, baseVoltage + faderRange);
		}
		else {
			const ScaleInfo& scale = SCALES[scaleIdx];
			bool isPenta = (scale.size == 5);
			const DeviationTier* tiers = isPenta ? PENTATONIC_TIERS : DIATONIC_TIERS;
			int numTiers = isPenta ? NUM_PENTATONIC_TIERS : NUM_DIATONIC_TIERS;

			float p[5];
			if (isPenta) {
				p[0] = stability + (1.0f - stability) * 0.10f;
				p[1] = p[0] + (1.0f - stability) * 0.45f;
				p[2] = 1.0f;
			} else {
				p[0] = stability + (1.0f - stability) * 0.05f;
				p[1] = p[0] + (1.0f - stability) * 0.30f;
				p[2] = p[1] + (1.0f - stability) * 0.30f;
				p[3] = p[2] + (1.0f - stability) * 0.20f;
				p[4] = 1.0f;
			}

			int maxTier = isPenta ? 2 : 4;
			int selectedTier = maxTier;
			for (int t = 0; t <= maxTier; t++) {
				if (tierRoll < p[t]) {
					selectedTier = t;
					break;
				}
			}

			if (selectedTier < numTiers) {
				const DeviationTier& tier = tiers[selectedTier];
				int idx = (int)(randFloat(rng) * tier.count) % tier.count;
				int scaleDegreeOffset = tier.offsets[idx];

				float baseSemiFromRoot = (baseVoltage - (float)root / 12.0f) * 12.0f;
				int baseSemiNorm = ((int)std::round(baseSemiFromRoot)) % 12;
				if (baseSemiNorm < 0) baseSemiNorm += 12;
				int baseOctave = (int)std::floor(baseSemiFromRoot / 12.0f);

				int baseDegree = 0;
				for (int d = 0; d < scale.size; d++) {
					if (scale.intervals[d] == baseSemiNorm) {
						baseDegree = d;
						break;
					}
				}

				bool goDown = (randFloat(rng) < 0.4f);
				int targetDegree, targetOctave;

				if (goDown) {
					int raw = baseDegree - scaleDegreeOffset;
					if (raw < 0) {
						targetOctave = baseOctave - 1;
						targetDegree = ((raw % scale.size) + scale.size) % scale.size;
					} else {
						targetOctave = baseOctave;
						targetDegree = raw;
					}
				} else {
					int raw = baseDegree + scaleDegreeOffset;
					targetOctave = baseOctave + raw / scale.size;
					targetDegree = raw % scale.size;
				}

				float targetSemi = targetOctave * 12 + scale.intervals[targetDegree];
				float dev = (float)root / 12.0f + targetSemi / 12.0f;
				return std::clamp(dev, baseVoltage - faderRange, baseVoltage + faderRange);
			}
			else {
				// Chromatic neighbor tier (diatonic only)
				int semiOffset = (randFloat(rng) < 0.5f) ? 1 : -1;
				float dev = baseVoltage + (float)semiOffset / 12.0f;
				return std::clamp(dev, baseVoltage - faderRange, baseVoltage + faderRange);
			}
		}
	}

	// ---- Consonance Scoring -------------------------------------------------

	float scoreConsonance(float candidateVolt, int voiceIdx) {
		float score = 0.0f;
		int count = 0;
		for (int v = 0; v < FUGUE_NUM_VOICES; v++) {
			if (v == voiceIdx) continue;
			int interval = (int)std::round((candidateVolt - voices[v].targetVoltage) * 12.0f);
			score += intervalConsonance(interval);
			count++;
		}
		return count > 0 ? score / (float)count : 1.0f;
	}

	// ---- Adaptive Slew ------------------------------------------------------

	void calculateSlewRate(int voiceIdx) {
		VoiceState& voice = voices[voiceIdx];

		if (slewPercent < 0.001f) {
			voice.slewRate = 0.0f;
			return;
		}

		// Find steps to next active gate for this voice
		int stepsToNext = 0;
		for (int i = 1; i <= numSteps; i++) {
			int checkStep = (voice.currentStep + i) % numSteps;
			int toggleIdx = checkStep * FUGUE_NUM_VOICES + voiceIdx;
			if (gateToggles[toggleIdx]) {
				stepsToNext = i;
				break;
			}
		}
		if (stepsToNext == 0) stepsToNext = numSteps;

		float timeAvailable = stepsToNext * voice.clockPeriod;
		float slewTime = std::max(slewPercent * timeAvailable, 0.001f);
		float voltageDiff = std::abs(voice.targetVoltage - voice.currentVoltage);

		if (voltageDiff < 0.0001f) {
			voice.slewRate = 0.0f;
		} else {
			voice.slewRate = voltageDiff / slewTime;
		}
	}

	void processSlew(int voiceIdx, float sampleTime) {
		VoiceState& voice = voices[voiceIdx];

		if (voice.slewRate <= 0.0f) {
			voice.currentVoltage = voice.targetVoltage;
		} else {
			float diff = voice.targetVoltage - voice.currentVoltage;
			float maxStep = voice.slewRate * sampleTime;
			if (std::abs(diff) <= maxStep) {
				voice.currentVoltage = voice.targetVoltage;
			} else {
				voice.currentVoltage += (diff > 0.0f ? maxStep : -maxStep);
			}
		}
	}

	// ---- Step Advance -------------------------------------------------------

	void onVoiceStepAdvance(int voiceIdx) {
		VoiceState& voice = voices[voiceIdx];

		float faderValue = faderValues[voice.currentStep];
		float baseVolt = faderToVoltage(faderValue, rootNote, scaleIndex, faderRangeVolts);

		// Wander is set externally before calling this
		// (stored per-voice as instability 0..1)
		float stability = 1.0f - voiceWander[voiceIdx];

		uint32_t seed = voice.stepCounter * 2654435761u
		              + voiceIdx * 340573321u
		              + voice.currentStep * 1234577u;
		if (seed == 0) seed = 1;

		if (harmonicLock) {
			float bestVolt = baseVolt;
			float bestScore = -1.0f;
			for (int c = 0; c < 3; c++) {
				uint32_t candidateSeed = seed + c * 7919u;
				if (candidateSeed == 0) candidateSeed = 1;
				float candidate = selectDeviationNote(
					baseVolt, stability, rootNote, scaleIndex, faderRangeVolts, candidateSeed);
				float score = scoreConsonance(candidate, voiceIdx);
				if (score > bestScore) {
					bestScore = score;
					bestVolt = candidate;
				}
			}
			voice.targetVoltage = bestVolt;
		} else {
			voice.targetVoltage = selectDeviationNote(
				baseVolt, stability, rootNote, scaleIndex, faderRangeVolts, seed);
		}

		calculateSlewRate(voiceIdx);
	}

	// ---- Per-voice wander (set from outside before step advance) ------------

	float voiceWander[FUGUE_NUM_VOICES] = {};

	// ---- Reset --------------------------------------------------------------

	void reset() {
		for (int v = 0; v < FUGUE_NUM_VOICES; v++) {
			voices[v].currentStep = 0;
			voices[v].stepCounter = 0;
			onVoiceStepAdvance(v);
		}
	}

	// ---- Process one voice clock tick ---------------------------------------
	// Call this when a rising edge is detected on the voice's clock input.

	void onClockRisingEdge(int voiceIdx) {
		VoiceState& voice = voices[voiceIdx];

		// Update clock period estimate
		if (voice.clockTimer > 0.001f) {
			voice.clockPeriod = voice.clockTimer;
		}
		voice.clockTimer = 0.0f;

		// Advance step
		voice.stepCounter++;
		voice.currentStep++;
		if (voice.currentStep >= numSteps) {
			voice.currentStep = 0;
		}

		onVoiceStepAdvance(voiceIdx);
	}

	// ---- Process slew for all voices (call every sample) --------------------

	void processSample(float sampleTime) {
		for (int v = 0; v < FUGUE_NUM_VOICES; v++) {
			voices[v].clockTimer += sampleTime;
			processSlew(v, sampleTime);
		}
	}

	// ---- Read outputs -------------------------------------------------------

	float getVoiceCV(int voiceIdx) const {
		return voices[voiceIdx].currentVoltage;
	}

	bool getVoiceGate(int voiceIdx) const {
		const VoiceState& voice = voices[voiceIdx];
		int toggleIdx = voice.currentStep * FUGUE_NUM_VOICES + voiceIdx;
		return voice.clockHigh && gateToggles[toggleIdx];
	}
};
