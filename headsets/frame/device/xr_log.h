/* XRService's log (Steam Frame), read through XRService's own open file: a log that was removed or renamed still counts.
 * "TrackingCameraInit: index: <index>. video device: <node>" names the video node of a tracking camera. */
#ifndef LHSYNC_HEADSETS_FRAME_XR_LOG_H
#define LHSYNC_HEADSETS_FRAME_XR_LOG_H

#include <stdio.h>
#include <string.h>

static inline int xl_is_log(const char *link) {
  const char *s = strstr(link, "/XRService-");
  return s && strstr(s, ".log");
}

static inline int xl_camera(const char *line, int *cam, char dev[64]) {
  const char *s = strstr(line, "TrackingCameraInit: index: ");
  return s && sscanf(s, "TrackingCameraInit: index: %d. video device: %63[^. \n]", cam, dev) == 2;
}

#endif
