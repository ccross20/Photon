#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QAudioFormat>
#include <QAudioSink>
#include <QMediaDevices>
#include <QSpan>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include "stemplayer.h"

namespace photon {

namespace {

constexpr int kRate = 44100;
constexpr int kPeakBlock = 256;   // frames per stored peak pair

QAudioFormat outputFormat(QAudioFormat::SampleFormat t_sampleFormat)
{
    QAudioFormat format;
    format.setSampleRate(kRate);
    format.setChannelCount(2);
    format.setSampleFormat(t_sampleFormat);
    return format;
}

qint16 toInt16(float t_value)
{
    return qint16(std::clamp(t_value, -1.0f, 1.0f) * 32767.0f);
}

// Appends a decoded buffer as 16-bit stereo, whatever the decoder produced.
void appendBuffer(const QAudioBuffer &t_buffer, QVector<qint16> &t_out)
{
    const QAudioFormat format = t_buffer.format();
    const int channels = format.channelCount();
    const qsizetype frames = t_buffer.frameCount();
    if(channels <= 0 || frames <= 0)
        return;

    const qsizetype start = t_out.size();
    t_out.resize(start + frames * 2);
    qint16 *out = t_out.data() + start;

    if(format.sampleFormat() == QAudioFormat::Int16 && channels == 2)
    {
        std::copy_n(t_buffer.constData<qint16>(), frames * 2, out);
        return;
    }
    const char *data = t_buffer.constData<char>();
    const int bytes = format.bytesPerSample();
    for(qsizetype f = 0; f < frames; ++f)
    {
        const char *frame = data + f * bytes * channels;
        const float left = format.normalizedSampleValue(frame);
        const float right = channels > 1 ? format.normalizedSampleValue(frame + bytes) : left;
        out[f * 2] = toInt16(left);
        out[f * 2 + 1] = toInt16(right);
    }
}

QVector<qint16> resampled(const QVector<qint16> &t_samples, int t_from, int t_to)
{
    const qsizetype frames = t_samples.size() / 2;
    const qsizetype outFrames = qsizetype(double(frames) * t_to / t_from);
    QVector<qint16> out(outFrames * 2);
    for(qsizetype f = 0; f < outFrames; ++f)
    {
        const double pos = double(f) * t_from / t_to;
        const qsizetype i = std::min<qsizetype>(qsizetype(pos), frames - 1);
        const qsizetype j = std::min<qsizetype>(i + 1, frames - 1);
        const double k = pos - double(i);
        for(int c = 0; c < 2; ++c)
            out[f * 2 + c] = qint16(t_samples[i * 2 + c] * (1.0 - k) + t_samples[j * 2 + c] * k);
    }
    return out;
}

} // namespace

StemPlayer::StemPlayer(QObject *t_parent) : QObject(t_parent)
{
    m_ticker = new QTimer(this);
    m_ticker->setInterval(16);
    connect(m_ticker, &QTimer::timeout, this, [this](){
        if(m_ended.exchange(false))
        {
            pause();
            seek(duration());
            return;
        }
        emit positionChanged(position());
    });
}

StemPlayer::~StemPlayer()
{
    pause();
    for(QAudioDecoder *decoder : m_decoders)
        delete decoder;
}

// ---- Loading ---------------------------------------------------------------

void StemPlayer::load(const QVector<Source> &t_sources)
{
    pause();
    for(QAudioDecoder *decoder : m_decoders)
        decoder->deleteLater();
    m_decoders.clear();
    m_tracks.clear();
    m_frame = 0;
    m_loadError.clear();
    m_pending = t_sources.size();
    if(t_sources.isEmpty())
        return;

    m_tracks.resize(t_sources.size());
    for(int i = 0; i < t_sources.size(); ++i)
    {
        m_tracks[i].name = t_sources[i].name;
        auto *decoder = new QAudioDecoder(this);
        m_decoders.append(decoder);
        decoder->setAudioFormat(outputFormat(QAudioFormat::Int16));
        decoder->setSource(QUrl::fromLocalFile(t_sources[i].path));
        connect(decoder, &QAudioDecoder::bufferReady, this, [this, i, decoder](){
            const QAudioBuffer buffer = decoder->read();
            if(!buffer.isValid())
                return;
            if(m_tracks[i].sampleRate == 0)
                m_tracks[i].sampleRate = buffer.format().sampleRate();
            appendBuffer(buffer, m_tracks[i].samples);
        });
        connect(decoder, &QAudioDecoder::finished, this, [this, i](){ decoded(i); });
        connect(decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), this, [this, i, decoder](QAudioDecoder::Error){
            if(m_loadError.isEmpty())
                m_loadError = m_tracks[i].name + ": " + decoder->errorString();
            decoded(i);
        });
        decoder->start();
    }
}

void StemPlayer::decoded(int t_track)
{
    if(t_track < 0 || t_track >= m_decoders.size() || !m_decoders[t_track])
        return;
    m_decoders[t_track]->deleteLater();
    m_decoders[t_track] = nullptr;
    finishTrack(m_tracks[t_track]);
    if(--m_pending > 0)
        return;

    m_decoders.clear();
    if(m_tracks.isEmpty() || m_tracks[0].samples.isEmpty())
    {
        const QString error = m_loadError.isEmpty() ? "The audio couldn't be decoded." : m_loadError;
        m_tracks.clear();
        emit loadFailed(error);
        return;
    }
    // A stem that failed is left out rather than failing the song.
    for(int i = m_tracks.size() - 1; i > 0; --i)
        if(m_tracks[i].samples.isEmpty())
            m_tracks.removeAt(i);
    updateMix();
    emit loaded();
}

void StemPlayer::finishTrack(Track &t_track)
{
    if(t_track.sampleRate > 0 && t_track.sampleRate != kRate)
        t_track.samples = resampled(t_track.samples, t_track.sampleRate, kRate);
    t_track.sampleRate = kRate;
    t_track.samples.squeeze();

    const qsizetype frames = t_track.samples.size() / 2;
    const qsizetype blocks = (frames + kPeakBlock - 1) / kPeakBlock;
    t_track.blockLow.resize(blocks);
    t_track.blockHigh.resize(blocks);
    int loudest = 1;
    for(qsizetype b = 0; b < blocks; ++b)
    {
        int low = 32767, high = -32768;
        const qsizetype end = std::min<qsizetype>(frames, (b + 1) * kPeakBlock);
        for(qsizetype f = b * kPeakBlock; f < end; ++f)
        {
            const int mono = (int(t_track.samples[f * 2]) + int(t_track.samples[f * 2 + 1])) / 2;
            low = std::min(low, mono);
            high = std::max(high, mono);
        }
        t_track.blockLow[b] = qint16(low);
        t_track.blockHigh[b] = qint16(high);
        loudest = std::max({loudest, -low, high});
    }
    t_track.scale = 1.0f / float(loudest);
}

// ---- Queries ---------------------------------------------------------------

QString StemPlayer::trackName(int t_track) const
{
    return t_track >= 0 && t_track < m_tracks.size() ? m_tracks[t_track].name : QString();
}

int StemPlayer::trackIndex(const QString &t_name) const
{
    for(int i = 0; i < m_tracks.size(); ++i)
        if(m_tracks[i].name == t_name)
            return i;
    return -1;
}

qint64 StemPlayer::frameCount() const
{
    return m_tracks.isEmpty() ? 0 : m_tracks[0].samples.size() / 2;
}

double StemPlayer::duration() const
{
    return double(frameCount()) / kRate;
}

bool StemPlayer::peaks(int t_track, double t_start, double t_end, float &t_low, float &t_high) const
{
    if(!isLoaded() || t_track < 0 || t_track >= m_tracks.size())
        return false;
    const Track &track = m_tracks[t_track];
    const qsizetype frames = track.samples.size() / 2;
    const qsizetype a = std::max<qsizetype>(0, qsizetype(t_start * kRate));
    const qsizetype b = std::min<qsizetype>(frames, qsizetype(std::ceil(t_end * kRate)));
    if(b <= a)
        return false;

    int low = 32767, high = -32768;
    if(b - a >= 2 * kPeakBlock)
    {
        for(qsizetype i = a / kPeakBlock; i <= (b - 1) / kPeakBlock; ++i)
        {
            low = std::min<int>(low, track.blockLow[i]);
            high = std::max<int>(high, track.blockHigh[i]);
        }
    }
    else
    {
        for(qsizetype f = a; f < b; ++f)
        {
            const int mono = (int(track.samples[f * 2]) + int(track.samples[f * 2 + 1])) / 2;
            low = std::min(low, mono);
            high = std::max(high, mono);
        }
    }
    t_low = std::max(-1.0f, low * track.scale);
    t_high = std::min(1.0f, high * track.scale);
    return true;
}

// ---- Mutes and solos -------------------------------------------------------

void StemPlayer::setMuted(int t_track, bool t_muted)
{
    if(t_track <= 0 || t_track >= m_tracks.size())
        return;
    m_tracks[t_track].muted = t_muted;
    updateMix();
}

bool StemPlayer::isMuted(int t_track) const
{
    return t_track > 0 && t_track < m_tracks.size() && m_tracks[t_track].muted;
}

void StemPlayer::setSolo(int t_track, bool t_solo)
{
    if(t_track <= 0 || t_track >= m_tracks.size())
        return;
    m_tracks[t_track].solo = t_solo;
    updateMix();
}

bool StemPlayer::isSolo(int t_track) const
{
    return t_track > 0 && t_track < m_tracks.size() && m_tracks[t_track].solo;
}

bool StemPlayer::isAudible(int t_track) const
{
    if(t_track <= 0)
        return t_track == 0 && (m_audible.load() & 1u);
    return t_track < m_tracks.size() && (m_audible.load() & (1u << t_track));
}

void StemPlayer::updateMix()
{
    // Bit 0 alone: the original mix. Otherwise the audible stems.
    const bool anySolo = std::any_of(m_tracks.cbegin() + std::min<qsizetype>(1, m_tracks.size()), m_tracks.cend(),
                                     [](const Track &t){ return t.solo; });
    quint32 stems = 0;
    bool all = true;
    for(int i = 1; i < m_tracks.size() && i < 32; ++i)
    {
        const bool on = anySolo ? m_tracks[i].solo : !m_tracks[i].muted;
        if(on)
            stems |= 1u << i;
        else
            all = false;
    }
    m_audible = all ? (stems | 1u) : stems;
}

// ---- Playback --------------------------------------------------------------

void StemPlayer::render(float *t_out, qsizetype t_frames)
{
    const quint32 audible = m_audible.load();
    const qint64 total = frameCount();
    qint64 frame = m_frame.load();
    constexpr float kScale = 1.0f / 32768.0f;

    std::fill_n(t_out, t_frames * 2, 0.0f);
    const qsizetype count = std::clamp<qint64>(total - frame, 0, t_frames);
    // The mix alone (bit 0) when everything's audible, else the stems.
    const int first = (audible & 1u) ? 0 : 1;
    const int last = (audible & 1u) ? 0 : int(m_tracks.size()) - 1;
    for(int i = first; i <= last; ++i)
    {
        if(!(audible & (1u << i)))
            continue;
        const QVector<qint16> &samples = m_tracks[i].samples;
        const qint64 available = std::clamp<qint64>(samples.size() / 2 - frame, 0, count);
        const qint16 *in = samples.constData() + frame * 2;
        for(qint64 s = 0; s < available * 2; ++s)
            t_out[s] += in[s] * kScale;
    }
    for(qsizetype s = 0; s < count * 2; ++s)
        t_out[s] = std::clamp(t_out[s], -1.0f, 1.0f);

    // Only advance if no seek happened while rendering.
    m_frame.compare_exchange_strong(frame, frame + count);
    if(count < t_frames)
        m_ended = true;
}

void StemPlayer::play()
{
    if(m_sink || !isLoaded())
        return;
    if(m_frame.load() >= frameCount())
        m_frame = 0;
    m_ended = false;

    m_sink = new QAudioSink(QMediaDevices::defaultAudioOutput(), outputFormat(QAudioFormat::Float), this);
    m_sink->setBufferFrameCount(1024);
    m_sink->start([this](QSpan<float> t_out){
        render(t_out.data(), t_out.size() / 2);
    });
    m_ticker->start();
    emit playingChanged(true);
}

void StemPlayer::pause()
{
    if(!m_sink)
        return;
    m_ticker->stop();
    m_sink->stop();
    delete m_sink;
    m_sink = nullptr;
    emit playingChanged(false);
    emit positionChanged(position());
}

void StemPlayer::togglePlay()
{
    if(isPlaying())
        pause();
    else
        play();
}

void StemPlayer::seek(double t_seconds)
{
    m_frame = std::clamp<qint64>(qint64(t_seconds * kRate), 0, frameCount());
    if(!isPlaying())
        emit positionChanged(position());
}

double StemPlayer::position() const
{
    return double(m_frame.load()) / kRate;
}

} // namespace photon
