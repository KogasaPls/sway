# Keep the policy test independent of the compositor and client tools.
# Section GC drops the rest of the command and output implementations.
policy = executable(
	'adaptive-sync-policy',
	'adaptive-sync-policy.c', 'adaptive-sync-config.c',
	'../sway/tree/output.c', '../sway/tree/view.c',
	'../sway/commands/allow_adaptive_sync.c', '../sway/commands.c',
	wl_protos_src,
	include_directories: sway_inc,
	dependencies: sway_deps,
	link_with: lib_sway_common,
	c_args: ['-ffunction-sections', '-fdata-sections'],
	link_args: ['-Wl,--gc-sections', '-Wl,--wrap=apply_output_configs'],
	override_options: ['b_ndebug=false'],
	build_by_default: false,
)
test('adaptive-sync-policy', policy)

test_env = {'SWAY_BUILD_DIR': meson.project_build_root()}
test('adaptive-sync', find_program('adaptive-sync.sh'), env: test_env, timeout: 120)

# Interposing on output commits requires a shared wlroots.
damage_log = ''
if wlroots.type_name() == 'pkgconfig'
	damage_log = shared_module(
		'fullscreen-damage',
		'fullscreen-damage.c',
		dependencies: [wlroots, pixman, cc.find_library('dl', required: false)],
		build_by_default: false,
	)
endif
test('fullscreen-damage', find_program('fullscreen-damage.sh'),
	args: [damage_log], env: test_env, timeout: 120)
