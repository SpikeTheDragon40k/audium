#pragma once

#include "playbackcontroller.h"

#include <QHash>
#include <QMap>

#include <atomic>

struct mpv_handle;
struct mpv_event;
struct mpv_node;

// PlaybackController backed by libmpv, audio only.
//
// mpv calls the wakeup callback from its own threads; the callback only posts
// a queued call, and all events are drained and handled on the Qt thread.
class MpvPlaybackBackend final : public PlaybackController
{
    Q_OBJECT

public:
    // `extraOptions` are applied after the defaults (tests use ao=null).
    explicit MpvPlaybackBackend(const QMap<QByteArray, QByteArray> &extraOptions = {}, QObject *parent = nullptr);
    ~MpvPlaybackBackend() override;

    bool isAvailable() const { return m_mpv != nullptr; }

protected:
    void backendLoad(const QList<TrackSource> &tracks, int startTrack, qint64 startOffsetMs) override;
    void backendPlay() override;
    void backendPause() override;
    void backendStop() override;
    void backendSeek(int trackIndex, qint64 offsetMs) override;
    void backendSetRate(double rate) override;
    void backendSetVolume(double volume) override;
    void backendSetAudioEffects(bool skipSilence, bool voiceBoost) override;

private:
    static void wakeup(void *context);
    void drainEvents();
    void handleEvent(const mpv_event &event);
    void handlePropertyChange(const mpv_event &event);
    void handleFileLoaded();
    void handleEndFile(const mpv_event &event);
    void updatePlayState();
    void applyPendingSeek();
    bool command(std::initializer_list<const char *> args);
    void seekInCurrentFile(qint64 offsetMs);
    void setFlag(const char *name, bool value);
    void setDouble(const char *name, double value);
    void handleSilenceMetadata(const mpv_node *node);
    // In file time (seconds), as the filter reports them.
    void enterSilence(double startSeconds);
    // `count`: the pause was played to its end, so report the time saved.
    void leaveSilence(bool count, double endSeconds = 0.0);

    mpv_handle *m_mpv = nullptr;
    std::atomic_bool m_wakeupPending = false;

    QHash<qint64, int> m_entryIndex; // mpv playlist entry id -> track index
    int m_playlistPos = -1;
    bool m_fileLoaded = false; // the file at m_playlistPos is loaded
    bool m_paused = true;
    bool m_wantPlaying = false;
    bool m_anyTrackLoaded = false;
    // The end of the book was reached and nothing was loaded or sought since.
    // Our own flag: mpv's eof-reached can still describe the previous file
    // right after a load.
    bool m_atEndOfBook = false;
    int m_pendingSeekTrack = -1;
    // After a load: the track that must load first. mpv may briefly start
    // another entry of the new playlist; those loads are ignored.
    int m_awaitTrack = -1;
    // After a seek, mpv's time-pos lags the target by the audio buffer
    // while paused. Until playback has moved past the target, the target is
    // reported instead (-1: not holding).
    qint64 m_seekHoldMs = -1;
    int m_seekHoldTrack = -1;
    qint64 m_seekHoldSince = 0;
    qint64 m_pendingSeekMs = 0;

    // Skipping silences: mpv's silencedetect filter reports where pauses
    // start and end (in file time, without changing the audio), and a pause
    // is played at a high speed until it ends. Positions stay exact, unlike
    // with a filter that cuts the audio (mpv's time-pos would follow the
    // shortened output).
    // Last values seen of the filter's (sticky) metadata keys: a changed
    // value is a new event.
    QByteArray m_lastSilenceStart;
    QByteArray m_lastSilenceEnd;
    bool m_inSilence = false; // playing a pause fast
    int m_silenceTrack = -1;
    double m_silenceFastFrom = 0.0; // file time (s) the fast part began
};
