// The ball as in a Falcon's log, rolling along the lowered left flipper, then the key:
// one line per case, to STALL.TXT. A regression test for the 68k float settings:
// with the FPU's extra precision the flipper stays down (angle about 0) in all cases.
//   make -f Makefile.atari stalltest     builds build/stall/PINBALL.PRG
//   PRG=$PWD/build/stall/PINBALL.PRG TOS=... tools/hatari_run.sh stall <script: wait 150>
//   result: build/hatari/stall/STALL.TXT, every angle should be 1.22
#define private public
#define protected public
#include "../src/pch.h"
#include "../src/options.h"
#include "../src/pb.h"
#include "../src/winmain.h"
#include "../src/TBall.h"
#include "../src/TFlipper.h"
#include "../src/TFlipperEdge.h"
#include "../src/TPinballTable.h"

#include "stall_cases.h"

namespace
{
	void Hook(unsigned frame)
	{
		auto table = pb::MainTable;
		if (!table || frame < 100)
			return;
		static unsigned n;
		int t;
		static FILE* out = fopen("STALL.TXT", "w");
		auto edge = table->FlipperL->FlipperEdge;
		if (table->BallList.empty())
			table->AddBall({1, 11});
		auto ball = table->BallList[0];
		const GameInput left{InputTypes::Keyboard, 0x2c};
		// All in one call, with fixed 120 Hz steps, so every build computes the same.
		ball->Position = {Cases[n][0], Cases[n][1], ball->Position.Z};
		ball->Direction = {-0.85f, 0.53f, 0};
		ball->Speed = Cases[n][2];
		ball->CollisionComp = nullptr;
		ball->ActiveFlag = 1;
		pb::InputDown(left);
		for (t = 0; t < 16; t++)
			pb::frame(1000.0f / 120);
		fprintf(out, "case %u %.2f %.2f %.2f: angle %.2f ball %.1f %.1f\n", n, Cases[n][0], Cases[n][1], Cases[n][2],
		        edge->CurrentAngle, ball->Position.X, ball->Position.Y);
		fflush(out);
		pb::InputUp(left);
		for (t = 0; t < 40; t++)
			pb::frame(1000.0f / 120);
		if (++n == sizeof Cases / sizeof *Cases)
		{
			fclose(out);
			exit(0);
		}
	}

	struct Install
	{
		Install() { winmain::FrameHook = Hook; }
	} install;
}
