#ifndef PHOTON_STEMPLAYER_H
#define PHOTON_STEMPLAYER_H

#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>
#include <memory>
#include "photon-global.h"

class QAudioDecoder;
class QAudioSink;
class QTimer;

namespace photon {

/**
 * Plays a song and its separated stems in lockstep, with any of the stems
 * muted or soloed. Every file is decoded into memory up front (16-bit stereo,
 * around 40 MB per track for a four-minute song) and mixed on the audio
 * thread, so muting is instant and the tracks can't drift apart.
 *
 * Track 0 is the full mix. While every stem is audible it is what plays (the
 * original, not a re-sum of the stems); once a stem is muted or another
 * soloed, the audible stems play instead. Without stems the mix just plays.
 *
 * Also keeps per-track peaks for drawing waveforms at any zoom.
 */
class PHOTONCORE_EXPORT StemPlayer : public QObject
{
    Q_OBJECT
public:
    struct Source
    {
        QString name;   // "mix", "drums", ...
        QString path;
    };

    explicit StemPlayer(QObject *parent = nullptr);
    ~StemPlayer();

    // Decodes the files in the background (stopping playback first); loaded()
    // or loadFailed() follows. The first source is the mix.
    void load(const QVector<Source> &sources);
    bool isLoading() const { return m_pending > 0; }
    bool isLoaded() const { return !m_tracks.isEmpty() && m_pending == 0; }

    int trackCount() const { return m_tracks.size(); }
    QString trackName(int track) const;
    int trackIndex(const QString &name) const;   // -1 when not loaded
    double duration() const;

    // A track's waveform over [start, end) seconds: lowest and highest sample,
    // scaled so the track's own loudest moment is 1. False when the range
    // holds no samples.
    bool peaks(int track, double start, double end, float &low, float &high) const;

    void setMuted(int track, bool muted);
    bool isMuted(int track) const;
    void setSolo(int track, bool solo);
    bool isSolo(int track) const;
    // Whether a stem is heard with the current mutes and solos.
    bool isAudible(int track) const;

    bool isPlaying() const { return m_sink != nullptr; }
    double position() const;

public slots:
    void play();
    void pause();
    void togglePlay();
    void seek(double seconds);

signals:
    void loaded();
    void loadFailed(const QString &error);
    void playingChanged(bool playing);
    // While playing, about 60 times a second.
    void positionChanged(double seconds);

private:
    struct Track
    {
        QString name;
        QVector<qint16> samples;   // interleaved stereo
        QVector<qint16> blockLow;  // per kPeakBlock frames, mono
        QVector<qint16> blockHigh;
        float scale = 1.0f;        // 1 / loudest sample
        int sampleRate = 0;
        bool muted = false;
        bool solo = false;
    };

    void decoded(int track);
    void finishTrack(Track &track);
    void updateMix();
    void render(float *out, qsizetype frames);
    qint64 frameCount() const;

    QVector<Track> m_tracks;
    QVector<QAudioDecoder *> m_decoders;
    int m_pending = 0;
    QString m_loadError;

    QAudioSink *m_sink = nullptr;
    QTimer *m_ticker = nullptr;

    // Shared with the audio thread.
    std::atomic<qint64> m_frame{0};
    std::atomic<quint32> m_audible{0};   // bit per track
    std::atomic<bool> m_ended{false};
};

} // namespace photon

#endif // PHOTON_STEMPLAYER_H
