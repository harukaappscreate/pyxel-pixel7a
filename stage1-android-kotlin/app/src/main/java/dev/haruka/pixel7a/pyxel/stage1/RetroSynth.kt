package dev.haruka.pixel7a.pyxel.stage1

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.util.Log
import kotlin.math.PI
import kotlin.math.abs

/**
 * Minimal software PCM synthesizer backed by AudioTrack (MODE_STREAM).
 * Mirrors the pull/push PCM data flow used with AAudio in Stage 2.
 */
class RetroSynth {
    companion object {
        const val SAMPLE_RATE = 48_000
        private const val CHUNK_SAMPLES = 512
        private const val MAX_GAIN = 0.25f
        private const val TAG = "PyxelStage1"
        private const val TWO_PI = (2.0 * PI)

        val WAVE_NAMES = arrayOf("SQUARE", "TRIANGLE", "PULSE25")
    }

    private data class TapVoice(
        val freqHz: Float,
        val wave: Int,
        var phase: Double = 0.0,
        var elapsedSamples: Int = 0,
        val totalSamples: Int = (SAMPLE_RATE * 0.22).toInt(),
    )

    private val lock = Any()
    private val tapVoices = ArrayList<TapVoice>()
    private var heldActive = false
    private var heldFreqHz = 440f
    private var heldWave = 0
    private var heldPhase = 0.0

    @Volatile
    private var running = false
    private var audioThread: Thread? = null

    fun start() {
        if (running) return
        running = true
        audioThread = Thread(::audioLoop, "RetroSynthAudio").also { it.start() }
    }

    fun stop() {
        if (!running) return
        running = false
        audioThread?.let {
            try {
                it.join(1000)
            } catch (_: InterruptedException) {
                Thread.currentThread().interrupt()
            }
        }
        audioThread = null
    }

    fun triggerTap(freqHz: Float, wave: Int) {
        synchronized(lock) {
            if (tapVoices.size >= 8) {
                tapVoices.removeAt(0)
            }
            tapVoices.add(TapVoice(freqHz = freqHz, wave = wave.coerceIn(0, 2)))
            heldActive = true
            heldFreqHz = freqHz
            heldWave = wave.coerceIn(0, 2)
        }
        Log.i(TAG, "Audio trigger freq=${"%.1f".format(freqHz)}Hz wave=${WAVE_NAMES[wave.coerceIn(0, 2)]}")
    }

    fun updateHold(freqHz: Float, wave: Int) {
        synchronized(lock) {
            heldActive = true
            heldFreqHz = freqHz
            heldWave = wave.coerceIn(0, 2)
        }
    }

    fun releaseHold() {
        synchronized(lock) {
            heldActive = false
        }
    }

    private fun sampleWave(phase: Double, wave: Int): Float {
        val norm = phase / TWO_PI
        return when (wave) {
            0 -> if (norm < 0.5) 1f else -1f
            1 -> {
                // Triangle wave [-1, 1]
                (4.0 * abs(norm - 0.5) - 1.0).toFloat()
            }
            else -> if (norm < 0.25) 1f else -1f
        }
    }

    private fun audioLoop() {
        val minBufBytes = AudioTrack.getMinBufferSize(
            SAMPLE_RATE,
            AudioFormat.CHANNEL_OUT_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )
        val chunkBytes = CHUNK_SAMPLES * 2
        val bufferBytes = maxOf(minBufBytes, chunkBytes * 4)

        val track = try {
            AudioTrack.Builder()
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_GAME)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                        .build(),
                )
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .setSampleRate(SAMPLE_RATE)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                        .build(),
                )
                .setBufferSizeInBytes(bufferBytes)
                .setTransferMode(AudioTrack.MODE_STREAM)
                .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                .build()
        } catch (t: Throwable) {
            Log.e(TAG, "AudioTrack init exception: ${t.message}", t)
            running = false
            return
        }

        if (track.state != AudioTrack.STATE_INITIALIZED) {
            Log.e(TAG, "AudioTrack failed to initialize (state=${track.state})")
            track.release()
            running = false
            return
        }

        track.play()
        Log.i(TAG, "AudioTrack started sampleRate=$SAMPLE_RATE bufferBytes=$bufferBytes")

        val pcm = ShortArray(CHUNK_SAMPLES)
        try {
            while (running) {
                synchronized(lock) {
                    for (i in 0 until CHUNK_SAMPLES) {
                        var mix = 0f

                        var idx = tapVoices.size - 1
                        while (idx >= 0) {
                            val v = tapVoices[idx]
                            val env = 1f - (v.elapsedSamples.toFloat() / v.totalSamples.toFloat())
                            if (env <= 0f) {
                                tapVoices.removeAt(idx)
                            } else {
                                mix += sampleWave(v.phase, v.wave) * env * env * 0.8f
                                v.phase += TWO_PI * v.freqHz / SAMPLE_RATE
                                if (v.phase >= TWO_PI) v.phase -= TWO_PI
                                v.elapsedSamples++
                            }
                            idx--
                        }

                        if (heldActive) {
                            mix += sampleWave(heldPhase, heldWave) * 0.45f
                            heldPhase += TWO_PI * heldFreqHz / SAMPLE_RATE
                            if (heldPhase >= TWO_PI) heldPhase -= TWO_PI
                        }

                        val scaled = (mix * MAX_GAIN).coerceIn(-1f, 1f)
                        pcm[i] = (scaled * Short.MAX_VALUE).toInt().toShort()
                    }
                }
                track.write(pcm, 0, CHUNK_SAMPLES, AudioTrack.WRITE_BLOCKING)
            }
        } finally {
            try {
                track.stop()
            } catch (_: IllegalStateException) {
            }
            track.release()
            Log.i(TAG, "AudioTrack released")
        }
    }
}
