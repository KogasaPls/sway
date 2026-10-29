#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_output.h>
#include "../sway/desktop/output.c"
#include "sway/commands.h"
#include "sway/config.h"
#include "sway/output.h"
#include "sway/server.h"
#include "sway/tree/container.h"
#include "sway/tree/root.h"
#include "sway/tree/view.h"
#include "sway/tree/workspace.h"

struct sway_server server;
struct sway_root *root;
struct sway_config *config;

void test_modeset_adaptive_sync(struct sway_output *output, struct sway_container *fullscreen);
void test_shared_identifier(struct sway_output *output);

static void expect(struct sway_output *output, bool wanted, const char *name) {
	assert(output_auto_adaptive_sync_wanted(output) == wanted);
	printf("PASS: %s\n", name);
}

static unsigned int frames;

static void count_frame(struct wl_listener *listener, void *data) {
	frames++;
}

static void test_command_schedules_frames(void) {
	struct sway_config *saved_config = config;
	struct sway_root *saved_root = root;
	frames = 0;
	struct sway_view view = {0};
	struct sway_container con = { .view = &view };
	struct sway_workspace workspace = {0};
	struct sway_config test_config = { .handler_context.container = &con };
	config = &test_config;
	struct wl_event_loop *loop = wl_event_loop_create();
	assert(loop);
	struct wl_listener listeners[3] = {0};
	struct wlr_output wlr_outputs[3] = {0};
	struct sway_output outputs[3] = {0};
	void *items[] = { &outputs[0], &outputs[1], &outputs[2] };
	list_t output_list = { .length = 3, .items = items };
	struct sway_root test_root = { .outputs = &output_list };
	root = &test_root;
	for (size_t i = 0; i < 3; ++i) {
		wlr_outputs[i].enabled = true;
		wlr_outputs[i].event_loop = loop;
		wlr_outputs[i].adaptive_sync_supported = true;
		wl_signal_init(&wlr_outputs[i].events.frame);
		wl_signal_init(&wlr_outputs[i].events.needs_frame);
		listeners[i].notify = count_frame;
		wl_signal_add(&wlr_outputs[i].events.frame, &listeners[i]);
		outputs[i].wlr_output = &wlr_outputs[i];
		outputs[i].current.active_workspace = &workspace;
		outputs[i].adaptive_sync_auto = i < 2;
		outputs[i].adaptive_sync_auto_rejected = true;
	}

	char *yes[] = { "yes" };
	struct cmd_results *result = cmd_allow_adaptive_sync(1, yes);
	assert(result->status == CMD_SUCCESS && view.allow_adaptive_sync);
	free_cmd_results(result);
	wl_event_loop_dispatch_idle(loop);
	assert(frames == 0 && outputs[0].adaptive_sync_auto_rejected);
	puts("PASS: a windowed opt-in leaves idle outputs and their rejections alone");

	root->current_fullscreen_global = &con;
	char *no[] = { "no" };
	result = cmd_allow_adaptive_sync(1, no);
	assert(result->status == CMD_SUCCESS && !view.allow_adaptive_sync);
	free_cmd_results(result);
	assert(wlr_outputs[0].needs_frame && wlr_outputs[1].needs_frame);
	assert(!wlr_outputs[2].needs_frame);
	wl_event_loop_dispatch_idle(loop);
	assert(frames == 2);
	assert(!outputs[0].adaptive_sync_auto_rejected);
	assert(!outputs[1].adaptive_sync_auto_rejected);
	assert(outputs[2].adaptive_sync_auto_rejected);
	puts("PASS: opt-out schedules idle auto outputs and clears rejected transitions");
	puts("PASS: a view change covers global fullscreen on multiple outputs");
	puts("PASS: explicit on/off outputs are not rescheduled or reset");

	wlr_outputs[0].needs_frame = false;
	result = cmd_allow_adaptive_sync(1, no);
	assert(result->status == CMD_SUCCESS && !wlr_outputs[0].needs_frame);
	free_cmd_results(result);
	puts("PASS: repeating the current opt-in does not schedule extra frames");

	root->current_fullscreen_global = NULL;
	struct sway_workspace other_workspace = {0};
	outputs[1].current.active_workspace = &other_workspace;
	outputs[1].adaptive_sync_auto_rejected = true;
	wlr_outputs[1].needs_frame = false;
	workspace.current.fullscreen = &con;
	result = cmd_allow_adaptive_sync(1, yes);
	assert(result->status == CMD_SUCCESS && view.allow_adaptive_sync);
	free_cmd_results(result);
	assert(wlr_outputs[0].needs_frame && !wlr_outputs[1].needs_frame);
	assert(outputs[1].adaptive_sync_auto_rejected);
	wl_event_loop_dispatch_idle(loop);
	assert(frames == 3);
	puts("PASS: a workspace fullscreen change wakes only its own output");

	struct sway_session_lock lock = {0};
	server.session_lock.lock = &lock;
	result = cmd_allow_adaptive_sync(1, no);
	assert(result->status == CMD_SUCCESS && !view.allow_adaptive_sync);
	free_cmd_results(result);
	wl_event_loop_dispatch_idle(loop);
	assert(frames == 3);
	server.session_lock.lock = NULL;
	puts("PASS: opt-out while locked does not reschedule the lock screen");
	config = saved_config;
	root = saved_root;
	wl_event_loop_destroy(loop);
}

static unsigned int tests, flips, notifications;
static bool fail_test, fail_change, fail_frame;

static int idle_timer_fired(void *data) {
	return 0;
}

static void test_output_manager_validation(struct sway_output *output) {
	struct wlr_output *wlr_output = output->wlr_output;
	struct wlr_output_configuration_v1 *request = wlr_output_configuration_v1_create();
	assert(request && wlr_output_configuration_head_v1_create(request, wlr_output));
	server.delayed_modeset = wl_event_loop_add_timer(wlr_output->event_loop,
		idle_timer_fired, NULL);
	assert(server.delayed_modeset);
	assert(wl_event_source_timer_update(server.delayed_modeset, 10) == 0);
	// The backend still reports fixed refresh while a new policy is queued.
	output->adaptive_sync_auto = false;
	struct wlr_output_configuration_head_v1 change = {0};
	change.state.output = wlr_output;
	change.state.enabled = true;
	assert(wlr_output->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED);
	struct output_config *oc = output_config_for_config_head(&change);
	assert(oc && oc->adaptive_sync == ADAPTIVE_SYNC_UNSET);
	free_output_config(oc);
	change.state.adaptive_sync_enabled = true;
	oc = output_config_for_config_head(&change);
	assert(oc && oc->adaptive_sync == ADAPTIVE_SYNC_ON);
	free_output_config(oc);
	puts("PASS: only a changed head can override a queued VRR policy");

	output_manager_apply(&server, request, true);
	assert(server.delayed_modeset);
	wl_event_source_remove(server.delayed_modeset);
	server.delayed_modeset = NULL;
	puts("PASS: successful output validation preserves a queued modeset");
}

void ipc_event_output(void) {
	notifications++;
}

static bool test_state(struct wlr_output *output, const struct wlr_output_state *state) {
	tests++;
	return !fail_test;
}

static bool commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
	flips++;
	// Even the fallback must carry the original scene damage.
	assert(state->committed & WLR_OUTPUT_STATE_DAMAGE);
	if (state->committed & WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED) {
		if (fail_change) {
			return false;
		}
		output->adaptive_sync_status = state->adaptive_sync_enabled ?
			WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED : WLR_OUTPUT_ADAPTIVE_SYNC_DISABLED;
	}
	return !fail_frame;
}

static void test_frame_transitions(struct sway_container *fullscreen) {
	struct wl_display *display = wl_display_create();
	assert(display);
	struct wlr_output_impl impl = { .test = test_state, .commit = commit_state };
	struct wlr_output wlr_output;
	wlr_output_init(&wlr_output, NULL, &impl, wl_display_get_event_loop(display), NULL);
	wlr_output_set_name(&wlr_output, "TEST-1");
	wlr_output.enabled = true;
	wlr_output.adaptive_sync_supported = true;
	struct sway_workspace workspace = { .current.fullscreen = fullscreen };
	struct sway_output output = {
		.wlr_output = &wlr_output,
		.server = &server,
		.current.active_workspace = &workspace,
		.adaptive_sync_auto = true,
	};
	wlr_output.data = &output;
	server.output_manager_v1 = wlr_output_manager_v1_create(display);
	assert(server.output_manager_v1);
	root->output_layout = wlr_output_layout_create(display);
	assert(root->output_layout);
	wl_list_init(&root->all_outputs);
	wl_list_insert(&root->all_outputs, &output.link);
	update_output_manager_config(&server);
	struct wlr_output_head_v1 *head = wl_container_of(
		server.output_manager_v1->heads.next, head, link);
	uint32_t serial = server.output_manager_v1->serial;
	assert(!head->state.adaptive_sync_enabled);

	struct wlr_output_state frame;
	wlr_output_state_init(&frame);
	// A distinct field lets the simulated backend verify the frame survives retries.
	frame.committed |= WLR_OUTPUT_STATE_DAMAGE;
	fail_test = true;
	assert(output_commit_frame(&output, &frame) && output.adaptive_sync_auto_rejected);
	assert(tests == 1 && flips == 1);
	assert(output_commit_frame(&output, &frame) && tests == 1 && flips == 2);
	workspace.current.fullscreen = NULL;
	assert(output_commit_frame(&output, &frame) && !output.adaptive_sync_auto_rejected);

	workspace.current.fullscreen = fullscreen;
	fail_test = false;
	assert(output_commit_frame(&output, &frame) && head->state.adaptive_sync_enabled);
	assert(server.output_manager_v1->serial != serial && notifications == 2);
	puts("PASS: a successful auto flip publishes the new head and invalidates its old serial");
	frame.committed &= ~WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
	struct wlr_output_configuration_head_v1 change = { .state = head->state };
	change.state.enabled = true;
	change.state.scale = 2;
	struct output_config *oc = output_config_for_config_head(&change);
	assert(oc && oc->adaptive_sync == ADAPTIVE_SYNC_UNSET && oc->scale == 2);
	free_output_config(oc);
	change.state.adaptive_sync_enabled = false;
	oc = output_config_for_config_head(&change);
	assert(oc && oc->adaptive_sync == ADAPTIVE_SYNC_OFF);
	free_output_config(oc);
	puts("PASS: a scale-only head preserves auto and a changed VRR value selects explicit off");
	output.adaptive_sync_auto = false;
	change.state.adaptive_sync_enabled = true;
	oc = output_config_for_config_head(&change);
	assert(oc && oc->adaptive_sync == ADAPTIVE_SYNC_ON);
	free_output_config(oc);
	output.adaptive_sync_auto = true;
	puts("PASS: explicit mode preserves the head value even when it matches the output");

	workspace.current.fullscreen = NULL;
	fail_change = true;
	unsigned int before = flips;
	assert(output_commit_frame(&output, &frame) && output.adaptive_sync_auto_rejected);
	assert(flips == before + 2 && head->state.adaptive_sync_enabled);
	before = tests;
	assert(output_commit_frame(&output, &frame) && tests == before);
	puts("PASS: rejected VRR transitions fall back and suppress retries");
	workspace.current.fullscreen = fullscreen;
	assert(output_commit_frame(&output, &frame) && !output.adaptive_sync_auto_rejected);
	workspace.current.fullscreen = NULL;
	fail_frame = true;
	assert(!output_commit_frame(&output, &frame) && !output.adaptive_sync_auto_rejected);
	fail_frame = fail_change = false;
	assert(output_commit_frame(&output, &frame) && !head->state.adaptive_sync_enabled);
	puts("PASS: a failure of the underlying frame leaves the transition eligible for retry");

	// Repaint while a configure delays entry to and exit from global fullscreen.
	frame.committed &= ~WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
	root->fullscreen_global = fullscreen;
	assert(output_commit_frame(&output, &frame) && !head->state.adaptive_sync_enabled);
	root->current_fullscreen_global = fullscreen;
	assert(output_commit_frame(&output, &frame) && head->state.adaptive_sync_enabled);
	frame.committed &= ~WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
	root->fullscreen_global = NULL;
	assert(output_commit_frame(&output, &frame) && head->state.adaptive_sync_enabled);
	root->current_fullscreen_global = NULL;
	assert(output_commit_frame(&output, &frame) && !head->state.adaptive_sync_enabled);
	puts("PASS: global fullscreen switches VRR only when the scene changes");

	test_modeset_adaptive_sync(&output, fullscreen);
	test_shared_identifier(&output);
	test_output_manager_validation(&output);
	wlr_output_state_finish(&frame);
	wl_list_remove(&output.link);
	wlr_output_finish(&wlr_output);
	wl_display_destroy(display);
	root->output_layout = NULL;
	server.output_manager_v1 = NULL;
}

static void test_cursor_wakeup(void) {
	struct wl_event_loop *loop = wl_event_loop_create();
	assert(loop);
	struct wlr_backend *backend = wlr_headless_backend_create(loop);
	assert(backend);
	struct wlr_output *wlr_output = wlr_headless_add_output(backend, 1280, 720);
	assert(wlr_output);
	struct wlr_scene *scene = wlr_scene_create();
	assert(scene);
	struct wlr_scene_output *scene_output = wlr_scene_output_create(scene, wlr_output);
	assert(scene_output);
	struct sway_output output = {
		.wlr_output = wlr_output,
		.scene_output = scene_output,
		.repaint_timer = wl_event_loop_add_timer(loop, idle_timer_fired, NULL),
	};
	assert(output.repaint_timer);
	// A presented buffer acknowledges the initial full-output damage.
	struct wlr_output_state initial = { .committed = WLR_OUTPUT_STATE_BUFFER };
	struct wlr_output_event_commit presented = { .state = &initial };
	wl_signal_emit_mutable(&wlr_output->events.commit, &presented);
	wl_event_loop_dispatch_idle(loop);
	assert(!wlr_scene_output_content_changed(scene_output));
	wlr_output->adaptive_sync_status = WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
	wlr_output->frame_pending = false;
	wlr_output->refresh = 144000;
	assert(!schedule_cursor_frame(&output, true, cursor_frame_max_delay_nsec));
	assert(schedule_cursor_frame(&output, true, 0));
	assert(output.waiting_for_content && !output.cursor_callback_nsec);
	assert(schedule_cursor_frame(&output, false, 0));
	assert(output.waiting_for_content && !wlr_output->frame_pending);
	assert(output.cursor_callback_nsec == 6000000);
	// New callback requests pull the deadline forward at most once.
	assert(wait_for_cursor_callback(&output, 1000000));
	assert(!output.cursor_callback_nsec && wait_for_cursor_callback(&output, 2000000));
	output.cursor_callback_nsec = 6000000;
	assert(!wait_for_cursor_callback(&output, 6000000));
	puts("PASS: idle cursor waits once and new callbacks keep their cadence");
	// New content uses the normal scene damage path while the cursor waits.
	float color[4] = { 1, 1, 1, 1 };
	assert(wlr_scene_rect_create(&scene->tree, 16, 16, color));
	assert(wlr_scene_output_content_changed(scene_output));
	assert(wlr_output->idle_frame && !output_defer_cursor_frame(&output, false));
	puts("PASS: scene damage schedules an immediate frame during cursor deferral");
	wl_event_source_remove(output.repaint_timer);
	wlr_scene_node_destroy(&scene->tree.node);
	wlr_backend_destroy(backend);
	wl_event_loop_destroy(loop);
}

int main(void) {
	test_cursor_wakeup();
	struct sway_root test_root = {0};
	root = &test_root;
	struct sway_session_lock lock = {0};
	struct sway_view opted = { .allow_adaptive_sync = true };
	struct sway_view unopted = {0};
	struct sway_container fullscreen = { .view = &unopted };
	struct sway_container other_fullscreen = { .view = &unopted };
	struct sway_container group = {0};
	struct sway_workspace workspace = {0};
	struct sway_workspace other_workspace = { .current.fullscreen = &other_fullscreen };
	struct sway_output output = {0};
	struct sway_output other_output = { .current.active_workspace = &other_workspace };

	expect(&output, false, "no active workspace does not request VRR");
	output.current.active_workspace = &workspace;
	expect(&output, false, "no fullscreen view does not request VRR");
	workspace.current.fullscreen = &fullscreen;
	expect(&output, false, "fullscreen windows default to opting out of VRR");
	fullscreen.view = &opted;
	expect(&output, true, "opted-in fullscreen view requests VRR");
	expect(&other_output, false, "another output's unopted view stays fixed refresh");
	server.session_lock.lock = &lock;
	expect(&output, false, "session lock overrides an opted-in fullscreen view");
	server.session_lock.lock = NULL;
	expect(&output, true, "unlock restores the fullscreen view's opt-in");
	workspace.current.fullscreen = NULL;
	expect(&output, false, "leaving fullscreen or its workspace stops requesting VRR");
	workspace.current.fullscreen = &fullscreen;
	opted.allow_adaptive_sync = false;
	expect(&output, false, "revoking opt-in stops requesting VRR while fullscreen");
	opted.allow_adaptive_sync = true;
	expect(&output, true, "restoring opt-in requests VRR while already fullscreen");
	root->current_fullscreen_global = &fullscreen;
	expect(&output, true, "opted-in global fullscreen requests VRR");
	expect(&other_output, true, "global fullscreen opt-in applies on each output");
	root->current_fullscreen_global = &other_fullscreen;
	expect(&output, false, "unopted global fullscreen overrides an opted-in workspace");
	root->current_fullscreen_global = &group;
	expect(&output, false, "a global fullscreen group is not an opted-in view");
	root->current_fullscreen_global = NULL;
	workspace.current.fullscreen = &group;
	expect(&output, false, "a workspace fullscreen group is not an opted-in view");
	test_frame_transitions(&fullscreen);
	test_command_schedules_frames();
	return 0;
}
