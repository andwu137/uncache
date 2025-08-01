#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
#	include <sys/types.h>
#	include <unistd.h>
#	include <dirent.h>
#endif

#define STRING_POOL_BUFFER_POWER 12
#define STRING_POOL_BUFFER_SIZE (1 << STRING_POOL_BUFFER_POWER)

struct string
{
	size_t length;
	char *start;
};

struct array_string
{
	size_t size;
	size_t capacity;
	struct string *buffer;
};

struct path_stack_elem
{
	size_t position;
	struct string directory;
	DIR *dir_handle;
};

struct path_stack
{
	size_t size;
	size_t capacity;
	struct path_stack_elem *buffer;
};

struct string_pool_buffer
{
	size_t remaining;
	char str_buffer[STRING_POOL_BUFFER_SIZE];
};

struct string_pool
{
	size_t size;
	size_t capacity;
	struct string_pool_buffer **buffer;
};

#define log_error(...) {fprintf(stderr, __VA_ARGS__); fputc('\n', stderr);}

#define init_array(xs, cap) { \
	(xs)->size = 0; \
	(xs)->capacity = cap; \
	(xs)->buffer = calloc((xs)->capacity, sizeof(*(xs)->buffer)); \
	if((xs)->buffer == NULL) { perror("failed to allocate buffer"); abort(); } \
}

#define append_array(xs, x) { \
	(xs)->buffer[(xs)->size++] = (x); \
	if((xs)->size == (xs)->capacity) \
	{ \
		(xs)->capacity <<= 1; \
		(xs)->buffer = reallocarray((xs)->buffer, (xs)->capacity, sizeof(*(xs)->buffer)); \
	} \
}

static inline
void
append_str_pool_empty(
		struct string_pool *str_pool)
{
	append_array(str_pool, calloc(1, sizeof(struct string_pool_buffer)));
	str_pool->buffer[str_pool->size - 1]->remaining = STRING_POOL_BUFFER_SIZE;
	if(str_pool->buffer[str_pool->size - 1] == NULL) { perror("failed to allocate buffer"); abort(); }
}

static inline
char *
alloc_string_pool(
		struct string_pool *str_pool,
		size_t num_alloc)
{
	char *out_str = NULL;

	if(num_alloc > STRING_POOL_BUFFER_SIZE) { goto EXIT; }

	// NOTE(andrew): naive allocation pattern
	for(size_t i = 0;
			i < str_pool->size;
			i++)
	{
		struct string_pool_buffer *block = str_pool->buffer[i];
		if(block->remaining > num_alloc)
		{
			out_str = &block->str_buffer[STRING_POOL_BUFFER_SIZE - block->remaining];
			block->remaining -= num_alloc;
		}
	}

	// not found
	if(out_str == NULL)
	{
		append_str_pool_empty(str_pool);
		out_str = &str_pool->buffer[str_pool->size - 1]->str_buffer[0];
		str_pool->buffer[str_pool->size - 1]->remaining -= num_alloc;
	}

EXIT:
	return(out_str);
}

static inline
struct string
copy_string_pool(
		struct string_pool *str_pool,
		char *str,
		size_t str_len)
{
	struct string s_str = {
		.start = alloc_string_pool(str_pool, str_len),
		.length = str_len,
	};
	memcpy(s_str.start, str, str_len);
	return(s_str);
}

int
main(
		void)
{
	static_assert(
			(STRING_POOL_BUFFER_SIZE & (STRING_POOL_BUFFER_SIZE - 1)) == 0,
			"string pool buffer size is not a power of 2");
	static_assert(
			STRING_POOL_BUFFER_SIZE >= PATH_MAX,
			"string pool buffer size is not greater than path max");
	chdir("../.."); // TODO(andrew): allow user to change path

	struct string_pool str_pool = {0};
	init_array(&str_pool, 4096);
	append_str_pool_empty(&str_pool);

	struct array_string found_list = {0};
	init_array(&found_list, 4096);

	struct array_string next_list = {0};
	init_array(&next_list, 4096);
	append_array(
			&next_list,
			copy_string_pool(&str_pool, ".", 1));

	struct path_stack path_arr = {0};
	init_array(&path_arr, PATH_MAX);

	char base_path[PATH_MAX] = {0};
	size_t base_path_size = 0;

	// search
	while(next_list.size > 0)
	{
		next_list.size--;

		// setup the base path
		struct path_stack_elem *path_elem = NULL;
		append_array(
				&path_arr,
				((struct path_stack_elem){
					.position = next_list.size,
					.directory = next_list.buffer[next_list.size],
					.dir_handle = NULL,
				}));
		path_elem = &path_arr.buffer[path_arr.size - 1]; // WARN(andrew): you cannot insert after this cache

		// generate base path
		// WARN(andrew): assuming that: the path length < PATH_MAX
		memcpy(
				base_path + base_path_size,
				path_elem->directory.start,
				path_elem->directory.length);
		base_path_size += path_elem->directory.length + 1;
		base_path[base_path_size - 1] = '/';
		base_path[base_path_size] = '\0';

		// enter new dir
		path_elem->dir_handle = opendir(base_path);
		if(path_elem->dir_handle == NULL) // open failed
		{
			if(errno != EACCES)
			{
				log_error("failed to opendir(%s): %d", base_path, errno);
				goto EXIT;
			}
			else
			{
				log_error("failed to opendir(%s): permission denied: %d", base_path, errno);
			}
		}
		else // search subdir
		{
			struct dirent *entry;
			while((entry = readdir(path_elem->dir_handle)) != NULL)
			{
				if(entry->d_name[0] == '.') { continue; }

				size_t entry_size = strlen(entry->d_name);
				switch(entry->d_type)
				{
				case DT_DIR: {
					append_array(
							&next_list,
							copy_string_pool(&str_pool, entry->d_name, entry_size));
				} break;

				default: {
					// PERF(andrew): wasting memory by always copying the path to the file
					size_t temp_length = base_path_size + entry_size;
					char *temp_str = alloc_string_pool(&str_pool, temp_length);
					memcpy(temp_str, base_path, base_path_size);
					memcpy(temp_str + base_path_size, entry->d_name, entry_size);
					append_array(
							&found_list,
							((struct string) {
								.start = temp_str,
								.length = temp_length,
							}));
				} break;
				}
			}
		}

		// remove anything from the base path that doesn't have anymore subdirs
		while(path_arr.size > 0
				&& path_arr.buffer[path_arr.size - 1].position >= next_list.size)
		{
			base_path_size -= path_arr.buffer[path_arr.size - 1].directory.length + 1;
			path_arr.size--;
			closedir(path_arr.buffer[path_arr.size].dir_handle);
		}
	}

	// print
	for(size_t i = 0;
			i < next_list.size;
			i++)
	{
		printf("final dir: ");
		fwrite(next_list.buffer[i].start, sizeof(char), next_list.buffer[i].length, stdout);
		putchar('\n');
	}

	for(size_t i = 0;
			i < found_list.size;
			i++)
	{
		printf("final other: ");
		fwrite(found_list.buffer[i].start, sizeof(char), found_list.buffer[i].length, stdout);
		putchar('\n');
	}

EXIT:
	free(path_arr.buffer);
	free(next_list.buffer);
	free(found_list.buffer);

	for(size_t i = 0;
			i < str_pool.size;
			i++)
	{
		free(str_pool.buffer[i]);
	}
	free(str_pool.buffer);
	return(0);
}
