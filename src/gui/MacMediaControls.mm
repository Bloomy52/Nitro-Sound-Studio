#import <MediaPlayer/MediaPlayer.h>
#include <dispatch/dispatch.h>

#include <QPointer>

#include "StudioController.h"

namespace {
enum class PlaybackCommand { Play, Pause, Toggle };

id addHandler(MPRemoteCommand *command, StudioController &studio, PlaybackCommand action)
{
    const QPointer<StudioController> controller(&studio);
    return [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!controller || !controller->active()) return;
            const bool paused = controller->paused();
            if (action == PlaybackCommand::Toggle ||
                (action == PlaybackCommand::Play && paused) ||
                (action == PlaybackCommand::Pause && !paused)) {
                controller->play();
            }
        });
        return MPRemoteCommandHandlerStatusSuccess;
    }];
}
} // namespace

void installMacMediaControls(StudioController &studio)
{
    MPRemoteCommandCenter *commands = MPRemoteCommandCenter.sharedCommandCenter;
    MPNowPlayingInfoCenter *nowPlaying = MPNowPlayingInfoCenter.defaultCenter;
    id play = addHandler(commands.playCommand, studio, PlaybackCommand::Play);
    id pause = addHandler(commands.pauseCommand, studio, PlaybackCommand::Pause);
    id toggle = addHandler(commands.togglePlayPauseCommand, studio, PlaybackCommand::Toggle);

    const auto update = [&studio, commands, nowPlaying] {
        const bool active = studio.active();
        commands.playCommand.enabled = active && studio.paused();
        commands.pauseCommand.enabled = active && !studio.paused();
        commands.togglePlayPauseCommand.enabled = active;
        if (!active) {
            if (nowPlaying.nowPlayingInfo) {
                nowPlaying.playbackState = MPNowPlayingPlaybackStateStopped;
                nowPlaying.nowPlayingInfo = nil;
            }
            return;
        }

        nowPlaying.nowPlayingInfo = @{
            MPMediaItemPropertyTitle: studio.title().toNSString(),
            MPNowPlayingInfoPropertyPlaybackRate: @(studio.paused() ? 0.0 : 1.0),
        };
        nowPlaying.playbackState = studio.paused() ? MPNowPlayingPlaybackStatePaused
                                                   : MPNowPlayingPlaybackStatePlaying;
    };
    update();
    QObject::connect(&studio, &StudioController::changed, &studio, update);
    QObject::connect(&studio, &QObject::destroyed, [commands, nowPlaying, play, pause, toggle] {
        [commands.playCommand removeTarget:play];
        [commands.pauseCommand removeTarget:pause];
        [commands.togglePlayPauseCommand removeTarget:toggle];
        if (nowPlaying.nowPlayingInfo) {
            nowPlaying.playbackState = MPNowPlayingPlaybackStateStopped;
            nowPlaying.nowPlayingInfo = nil;
        }
    });
}
