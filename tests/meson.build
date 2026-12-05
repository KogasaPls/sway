foreach name : ['adaptive-sync', 'fullscreen-damage']
	test(name, find_program(name + '.sh'),
		env: {'SWAY_BUILD_DIR': meson.project_build_root()},
		timeout: 120,
	)
endforeach
