cc "${task_cflags[@]}" -Werror=implicit-function-declaration task_support/api_consumer.c "$task_app_dir/ass_karaoke.o" "${task_libs[@]}" -o .task-build/api_consumer
.task-build/api_consumer
cc "${task_cflags[@]}" -Werror=implicit-function-declaration examples/karaoke_local.c "$task_app_dir/ass_karaoke.o" "${task_libs[@]}" -o .task-build/example
cc task_support/check_ppm.c -o .task-build/check_ppm
picture_dir=$(mktemp -d .task-build/picture.XXXXXX)
trap 'rm -rf "$picture_dir"' EXIT
.task-build/example "$picture_dir/karaoke.ppm"
.task-build/check_ppm "$picture_dir/karaoke.ppm"
