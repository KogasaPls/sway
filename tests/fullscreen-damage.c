// Record damage submitted by the test compositor to its headless outputs.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <wlr/types/wlr_output.h>

bool wlr_output_commit_state(struct wlr_output *output,
		const struct wlr_output_state *state) {
	static bool (*commit)(struct wlr_output *, const struct wlr_output_state *);
	if (!commit) {
		commit = dlsym(RTLD_NEXT, "wlr_output_commit_state");
		if (!commit) {
			abort();
		}
	}

	bool accepted = commit(output, state);
	if (accepted && (state->committed & WLR_OUTPUT_STATE_DAMAGE) &&
			pixman_region32_not_empty(&state->damage)) {
		fprintf(stderr, "committed damage %s\n", output->name);
	}
	return accepted;
}
