/* What the film that plays tells the system (Apple: macOS, iOS and tvOS): its title, place and length for Now Playing
   (the lock screen, Control Center, the Apple TV's home screen), and the system's play, pause, skip and scrub
   commands (the headphones, the Mac's media keys, Control Center) given back to the player. Nothing is shown or taken
   while no film is open: the commands are switched off, so a Mac's media keys reach the app that does play. */
#ifndef SB_NOWPLAYING_H
#define SB_NOWPLAYING_H
void nowplaying_init(void); /* once, after the window: the audio session and the command handlers */
/* every frame, on the app thread: the queued commands run, and the state is told when it changed */
void nowplaying_tick(int away);
void video_sound_again(void); /* video_apple.c: the film's sound output made again (nowplaying_apple.m asks) */
#endif
