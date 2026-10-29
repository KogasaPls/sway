#include <assert.h>
#include <stdio.h>
#include "../sway/config/output.c"
#include "sway/tree/workspace.h"

// The manager test isolates its response to a successful backend validation.
// The IPC test separately exercises a real headless test and apply.
bool __wrap_apply_output_configs(struct output_config **overrides, size_t len,
		bool test_only, bool degrade_to_off) {
	assert(test_only && !degrade_to_off && len == 1 && overrides[0]);
	return true;
}

static void store_policy(const char *selector, enum adaptive_sync_mode mode) {
	struct output_config *oc = new_output_config(selector);
	assert(oc);
	oc->adaptive_sync = mode;
	store_output_config(oc);
}

static void expect_policy(struct sway_output *output, enum adaptive_sync_mode mode,
		struct output_config **heads, size_t len) {
	struct output_config *oc = resolve_output_config(output, heads, len);
	assert(oc && oc->adaptive_sync == mode);
	free_output_config(oc);
}

void test_shared_identifier(struct sway_output *output) {
	struct sway_config test_config = { .output_configs = create_list() };
	assert(test_config.output_configs);
	struct sway_config *saved_config = config;
	config = &test_config;
	struct wlr_output other_wlr = { .name = "TEST-2" };
	struct sway_output other = { .wlr_output = &other_wlr };
	wl_list_insert(&root->all_outputs, &other.link);
	char id[128], other_id[128];
	output_get_identifier(id, sizeof(id), output);
	output_get_identifier(other_id, sizeof(other_id), &other);
	assert(strcmp(id, other_id) == 0);
	store_policy(id, ADAPTIVE_SYNC_AUTO);

	struct output_config *heads[] = {
		new_output_config(output->wlr_output->name), new_output_config(other_wlr.name),
	};
	assert(heads[0] && heads[1]);
	heads[0]->adaptive_sync = ADAPTIVE_SYNC_OFF;
	heads[1]->scale = 2; // Replays the second head without changing its policy.
	expect_policy(output, ADAPTIVE_SYNC_OFF, heads, 2);
	expect_policy(&other, ADAPTIVE_SYNC_AUTO, heads, 2);
	expect_policy(output, ADAPTIVE_SYNC_AUTO, NULL, 0);
	store_output_config(heads[0]);
	store_output_config(heads[1]);
	expect_policy(output, ADAPTIVE_SYNC_OFF, NULL, 0);
	expect_policy(&other, ADAPTIVE_SYNC_AUTO, NULL, 0);
	puts("PASS: applying one connector override preserves its identical peer's auto policy");

	wl_list_remove(&other.link);
	store_policy(id, ADAPTIVE_SYNC_ON);
	expect_policy(output, ADAPTIVE_SYNC_ON, NULL, 0);
	wl_list_insert(&root->all_outputs, &other.link);
	expect_policy(&other, ADAPTIVE_SYNC_ON, NULL, 0);
	store_policy("*", ADAPTIVE_SYNC_OFF);
	store_policy(other_wlr.name, ADAPTIVE_SYNC_AUTO);
	expect_policy(output, ADAPTIVE_SYNC_OFF, NULL, 0);
	expect_policy(&other, ADAPTIVE_SYNC_AUTO, NULL, 0);
	puts("PASS: later identifier, wildcard and connector policies reach the matching outputs");

	wl_list_remove(&other.link);
	for (int i = 0; i < test_config.output_configs->length; i++) {
		free_output_config(test_config.output_configs->items[i]);
	}
	list_free(test_config.output_configs);
	config = saved_config;
}

void test_modeset_adaptive_sync(struct sway_output *output, struct sway_container *fullscreen) {
	struct wlr_output *wlr_output = output->wlr_output;
	struct sway_workspace *workspace = output->current.active_workspace;
	struct output_config *oc = new_output_config(wlr_output->name);
	assert(oc);
	oc->scale = 2;
	oc->adaptive_sync = ADAPTIVE_SYNC_AUTO;
	for (int enabled = 0; enabled <= 1; enabled++) {
		wlr_output->adaptive_sync_status = enabled ?
			WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED : WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
		workspace->current.fullscreen = enabled ? NULL : fullscreen;
		wlr_output->needs_frame = false;
		wlr_output->frame_pending = false;
		struct wlr_output_state pending;
		wlr_output_state_init(&pending);
		queue_output_config(oc, output, &pending);
		assert((pending.committed & WLR_OUTPUT_STATE_SCALE) && pending.scale == 2);
		assert(!(pending.committed & WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED));
		finalize_adaptive_sync(output, oc, &pending);
		assert(wlr_output->idle_frame && !output->adaptive_sync_auto_rejected);
		wl_event_loop_dispatch_idle(wlr_output->event_loop);
		wlr_output_state_finish(&pending);
	}
	puts("PASS: auto applies the modeset and schedules both VRR transitions on a frame");

	wlr_output->adaptive_sync_status = WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
	workspace->current.fullscreen = fullscreen;
	struct wlr_output_state pending;
	wlr_output_state_init(&pending);
	wlr_output_state_set_adaptive_sync_enabled(&pending, false);
	finalize_adaptive_sync(output, oc, &pending);
	assert(output->adaptive_sync_auto_rejected && !wlr_output->idle_frame);
	puts("PASS: a modeset which needs VRR off retains its fallback");

	oc->adaptive_sync = ADAPTIVE_SYNC_ON;
	queue_output_config(oc, output, &pending);
	assert((pending.committed & WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED) &&
		pending.adaptive_sync_enabled);
	oc->adaptive_sync = ADAPTIVE_SYNC_OFF;
	queue_output_config(oc, output, &pending);
	assert((pending.committed & WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED) &&
		!pending.adaptive_sync_enabled);
	puts("PASS: explicit on and off are applied in the modeset");
	wlr_output_state_finish(&pending);
	free_output_config(oc);
}
