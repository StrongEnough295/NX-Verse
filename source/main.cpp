#include "nxverse.hpp"
#include <SDL2/SDL_image.h>

int main(int argc, char* argv[]) {
	romfsInit();
	socketInitializeDefault();
	load_server_url();
	SDL_Init(SDL_INIT_VIDEO);
	TTF_Init();
	IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
	run_nxverse_app();
	socketExit();
	romfsExit();
	return 0;
}