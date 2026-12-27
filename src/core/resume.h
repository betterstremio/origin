/* Where a title goes on from. No app state: tests/place runs it. Seconds; a length of 0 is not known */
#pragma once

/* a second a film can be at: a number, and not over a week */
int resume_sane(double sec);
/* The place kept in the library, for playing on from: past the first 5 s, not in the last 30 s, and not at the end
   (past 95 %, where it counts as watched: a film left in its credits begins again). 0: from the start */
double resume_kept(double place, double length);
/* The same moment in the file that opens, once its length is known. A place in it stays; one past its end (or in its
   last 30 s) came from a longer version, of this length: the same share of the film. 0: from the start */
double resume_fit(double place, double length, double now);
/* 1: a "length" of under half of either is no shorter version: it is as far as a film that is converted while it is
   sent has come. The place stays as it is (resume_fit) */
int resume_unread(double place, double length, double now);
