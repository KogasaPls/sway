#include <strings.h>
#include "sway/commands.h"
#include "sway/config.h"
#include "sway/output.h"
#include "sway/tree/view.h"

struct cmd_results *cmd_allow_adaptive_sync(int argc, char **argv) {
	struct cmd_results *error = checkarg(argc, "allow_adaptive_sync",
		EXPECTED_EQUAL_TO, 1);
	if (error) {
		return error;
	}

	struct sway_container *con = config->handler_context.container;
	if (!con || !con->view) {
		return cmd_results_new(CMD_INVALID,
			"Adaptive sync can only be allowed on views");
	}

	struct sway_view *view = con->view;
	bool allowed;
	if (strcasecmp(argv[0], "yes") == 0) {
		allowed = true;
	} else if (strcasecmp(argv[0], "no") == 0) {
		allowed = false;
	} else if (strcasecmp(argv[0], "toggle") == 0) {
		allowed = !view->allow_adaptive_sync;
	} else {
		return cmd_results_new(CMD_INVALID,
			"Expected allow_adaptive_sync yes|no|toggle");
	}

	if (view->allow_adaptive_sync != allowed) {
		view->allow_adaptive_sync = allowed;
		output_update_adaptive_sync(view);
	}

	return cmd_results_new(CMD_SUCCESS, NULL);
}
