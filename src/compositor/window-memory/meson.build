# Remembers and restores each application's last top-level window position.

shared_module(
    'window-memory',
    ['window-memory.cpp', 'window-memory-logic.cpp'],
    dependencies: [wayfire],
    cpp_args: wayfire_plugin_args,
    install: true,
    install_dir: wayfire_plugin_dir,
)
install_data('metadata/window-memory.xml', install_dir: wayfire_metadata_dir)
