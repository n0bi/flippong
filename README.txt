Drop this folder into:
  flipperzero-firmware/applications_user/pong_zero/

Build commands:
  ./fbt fap_pong_zero
  ./fbt build APPSRC=applications_user/pong_zero
  ./fbt launch APPSRC=applications_user/pong_zero

Notes:
- application.fam defines an EXTERNAL app (.fap).
- The app entry point is pong_zero_app(void* p).
- The game uses Up/Down to move, OK to start/restart, Back to exit.
