#ifndef _SWAY_IPC_SERVER_H
#define _SWAY_IPC_SERVER_H
#include <sys/socket.h>
#include "sway/config.h"
#include "sway/input/input-manager.h"
#include "sway/tree/container.h"
#include "ipc.h"

struct sway_server;

void ipc_init(struct sway_server *server);

struct sockaddr_un *ipc_user_sockaddr(void);

void ipc_event_workspace(struct sway_workspace *old,
		struct sway_workspace *new, const char *change);
void ipc_event_window(struct sway_container *window, const char *change);
void ipc_event_barconfig_update(struct bar_config *bar);
void ipc_event_bar_state_update(struct bar_config *bar);
void ipc_event_mode(const char *mode, bool pango);
void ipc_event_shutdown(const char *reason);
/* Returns a snapshot to json_object_put(), or NULL if no event is needed. */
struct json_object *ipc_binding_event(struct sway_binding *binding);
/* Sets the change field and sends the event. The caller keeps its reference. */
void ipc_send_binding_event(struct json_object *event, const char *change);
void ipc_event_input(const char *change, struct sway_input_device *device);
void ipc_event_output(void);

#endif
