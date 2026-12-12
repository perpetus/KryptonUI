#ifndef KRYPTON_UI_ABI_LIBRARY_H_
#define KRYPTON_UI_ABI_LIBRARY_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Downloads, sidebar media sessions and the library panel. Records are copied
 * during each call. Downloads keep host order: a new id appends, so the newest
 * download is last. Publish the downloads that the stack and the library show,
 * usually this session's and recent history. */
typedef enum KrDownloadState {
  KR_DOWNLOAD_IN_PROGRESS = 0,
  KR_DOWNLOAD_PAUSED = 1, /* stopped with resumable partial data */
  KR_DOWNLOAD_COMPLETE = 2,
  KR_DOWNLOAD_CANCELLED = 3,
  KR_DOWNLOAD_FAILED = 4
} KrDownloadState;
enum KrDownloadFlags {
  KR_DOWNLOAD_PROGRESS_KNOWN = 1u << 0,
  KR_DOWNLOAD_FILE_EXISTS = 1u << 1, /* the finished file can be shown */
  KR_DOWNLOAD_OPEN_WHEN_DONE = 1u << 2,
  KR_DOWNLOAD_BLOCKED = 1u << 3, /* blocked by reputation or policy */
  KR_DOWNLOAD_STARTED = 1u << 4  /* one-shot; not restored inventory */
};
typedef struct KrDownload {
  size_t struct_size;
  KrDownloadId id;
  uint32_t state; /* KrDownloadState */
  uint32_t flags; /* KrDownloadFlags */
  float progress; /* 0..1 with PROGRESS_KNOWN */
  KrStr file_name;
  KrStr status;    /* localized: transfer and speed, or size, site and date */
  KrImageId icon;  /* file icon, or a finished picture's preview; 0: none */
  KrStr file_path; /* Full path of a finished file that is still present and
                      is neither dangerous nor insecure. Empty otherwise. */
} KrDownload;
typedef enum KrDownloadCommand {
  /* Finished: open. In progress: toggle open-when-done. Failed: retry when
   * possible, otherwise open the source page. Blocked: ask to unblock. */
  KR_DOWNLOAD_OPEN = 0,
  KR_DOWNLOAD_CANCEL = 1, /* also removes partial data */
  KR_DOWNLOAD_SHOW_IN_FOLDER = 2,
  KR_DOWNLOAD_REMOVE = 3 /* removes a canceled or failed download from history and the list */
} KrDownloadCommand;

enum KrMediaFlags {
  KR_MEDIA_PLAYING = 1u << 0,
  KR_MEDIA_MUTED = 1u << 1, /* the tab's audio is muted */
  KR_MEDIA_CAN_PLAY_PAUSE = 1u << 2,
  KR_MEDIA_CAN_PREVIOUS = 1u << 3,
  KR_MEDIA_CAN_NEXT = 1u << 4,
  KR_MEDIA_CAN_SEEK = 1u << 5,
  KR_MEDIA_CAN_PICTURE_IN_PICTURE = 1u << 6,
  KR_MEDIA_PICTURE_IN_PICTURE = 1u << 7, /* or page fullscreen: no card */
  KR_MEDIA_SHARING = 1u << 8, /* camera, microphone or screen capture */
  KR_MEDIA_MICROPHONE_MUTED = 1u << 9,
  KR_MEDIA_CAMERA_MUTED = 1u << 10,
  /* The capture can be muted from the card; without these the device
   * indicators show but cannot be clicked. */
  KR_MEDIA_CAN_TOGGLE_MICROPHONE = 1u << 11,
  KR_MEDIA_CAN_TOGGLE_CAMERA = 1u << 12
};
/* One active media session or capture in a tab. position is in seconds at the
 * time of this call and advances at playback_rate while PLAYING. A duration of
 * at least 900000 seconds (a live stream) hides the position row. */
typedef struct KrMediaSession {
  size_t struct_size;
  KrMediaId id;
  KrTabId tab;
  uint32_t flags; /* KrMediaFlags */
  KrStr title;
  KrStr artist;
  KrImageId icon; /* 0 uses the tab's favicon */
  double position;
  double duration;
  double playback_rate;
} KrMediaSession;
typedef enum KrMediaCommand {
  KR_MEDIA_PLAY_PAUSE = 0,
  KR_MEDIA_PREVIOUS = 1,
  KR_MEDIA_NEXT = 2,
  KR_MEDIA_TOGGLE_MUTE = 3,
  KR_MEDIA_TOGGLE_PICTURE_IN_PICTURE = 4,
  KR_MEDIA_CLOSE = 5, /* pause, or stop sharing; the host then removes it */
  KR_MEDIA_FOCUS = 6, /* show the tab that plays it */
  KR_MEDIA_TOGGLE_MICROPHONE = 7,
  KR_MEDIA_TOGGLE_CAMERA = 8
} KrMediaCommand;

typedef enum KrLibrarySection {
  KR_LIBRARY_MEDIA = 0,
  KR_LIBRARY_DOWNLOADS = 1, /* drawn from the published downloads */
  KR_LIBRARY_BOOSTS = 2,
  KR_LIBRARY_SPACES = 3, /* drawn from the published spaces and tabs */
  KR_LIBRARY_HISTORY = 4,
  KR_LIBRARY_ROUTING = 5
} KrLibrarySection;
enum KrLibrarySectionFlags {
  KR_LIBRARY_SECTION_HIDDEN = 1u << 0,  /* no tab, e.g. spaces in private */
  KR_LIBRARY_SECTION_ENABLED = 1u << 1, /* media: the user opted in */
  KR_LIBRARY_SECTION_LOADING = 1u << 2
};
typedef struct KrLibrarySectionState {
  size_t struct_size;
  uint32_t section; /* KrLibrarySection */
  uint32_t flags;   /* KrLibrarySectionFlags */
} KrLibrarySectionState;
enum KrLibraryItemFlags {
  KR_LIBRARY_ITEM_VIDEO = 1u << 0,  /* media tile gets a play badge */
  KR_LIBRARY_ITEM_FILE = 1u << 1,   /* image is a file icon, not a picture */
  KR_LIBRARY_ITEM_ENABLED = 1u << 2 /* boosts: switched on */
};
/* Media files, boosts and history rows. Consecutive items sharing a nonempty
 * group (a date or site) are drawn under one heading. */
typedef struct KrLibraryItem {
  size_t struct_size;
  KrLibraryItemId id;
  uint32_t section; /* MEDIA, BOOSTS, HISTORY or ROUTING */
  uint32_t flags;   /* KrLibraryItemFlags */
  KrStr title;
  KrStr subtitle;
  KrStr group;
  KrImageId image; /* picture, file icon or favicon; 0: none */
} KrLibraryItem;
typedef enum KrLibraryCommand {
  KR_LIBRARY_OPEN = 0,   /* open or reopen the item */
  KR_LIBRARY_ENABLE = 1, /* media opt-in; item is 0 */
  KR_LIBRARY_TOGGLE = 2, /* boosts: switch on or off */
  KR_LIBRARY_REMOVE = 3, /* history: forget the page */
  KR_LIBRARY_CREATE = 4  /* routing/boosts: create a record; item is 0 */
} KrLibraryCommand;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_LIBRARY_H_ */
