// SPDX-License-Identifier: GPL-2.0-only
/*
 * s10-g3d-render - offscreen EGL workload for the Mali-G76 (Panfrost) on
 * Exynos 9820 (beyond2lte). Used by the issue-#11 G3D power-domain
 * measurement to force runtime-PM wake cycles with a real GPU render load.
 *
 * Surfaceless EGL context, 1024x1024 RGBA8 FBO, one glFinish() per frame.
 * Prints total frames and mean fps on exit; exit 0 on success.
 *
 * Build: gcc -O2 -Wall -Wextra -Werror -o s10-g3d-render s10-g3d-render.c -lEGL -lGLESv2
 * Usage: s10-g3d-render <seconds>
 */
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static const char *VS =
	"#version 310 es\n"
	"precision highp float;\n"
	"precision highp int;\n"
	"in vec2 pos;\n"
	"out vec2 uv;\n"
	"void main(){ uv = pos * 0.5 + 0.5; gl_Position = vec4(pos, 0.0, 1.0); }\n";

static const char *FS =
	"#version 310 es\n"
	"precision highp float;\n"
	"precision highp int;\n"
	"in vec2 uv;\n"
	"out vec4 color;\n"
	"void main(){\n"
	"  vec2 z = (uv - 0.5) * 3.0;\n"
	"  vec2 c = vec2(0.36, 0.10);\n"
	"  float m = 0.0;\n"
	"  for (int i = 0; i < 128; i++) {\n"
	"    z = vec2(z.x * z.x - z.y * z.y, 2.0 * z.x * z.y) + c;\n"
	"    m += step(length(z), 2.0);\n"
	"  }\n"
	"  color = vec4(m / 128.0, uv.x, uv.y, 1.0);\n"
	"}\n";

static GLuint compile(GLenum type, const char *src)
{
	GLuint s = glCreateShader(type);
	glShaderSource(s, 1, &src, NULL);
	glCompileShader(s);
	GLint ok = 0;
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[512];
		glGetShaderInfoLog(s, sizeof(log), NULL, log);
		fprintf(stderr, "shader compile failed: %s\n", log);
		exit(2);
	}
	return s;
}

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: s10-g3d-render <seconds>\n");
		return 1;
	}
	int seconds = atoi(argv[1]);
	if (seconds <= 0 || seconds > 3600)
		return 1;

	/* Surfaceless: no DRM-master conflict with the running compositor. */
	setenv("EGL_PLATFORM", "surfaceless", 1);

	EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (dpy == EGL_NO_DISPLAY) {
		fprintf(stderr, "eglGetDisplay failed\n");
		return 3;
	}
	if (!eglInitialize(dpy, NULL, NULL)) {
		fprintf(stderr, "eglInitialize failed 0x%x\n", eglGetError());
		return 3;
	}
	if (!eglBindAPI(EGL_OPENGL_ES_API)) {
		fprintf(stderr, "eglBindAPI failed 0x%x\n", eglGetError());
		return 3;
	}
	const EGLint cfg_attr[] = {
		EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
		EGL_NONE
	};
	EGLConfig cfg;
	EGLint n = 0;
	if (!eglChooseConfig(dpy, cfg_attr, &cfg, 1, &n) || n != 1) {
		fprintf(stderr, "eglChooseConfig failed (n=%d)\n", n);
		return 3;
	}
	const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
	EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
	if (ctx == EGL_NO_CONTEXT) {
		fprintf(stderr, "eglCreateContext failed 0x%x\n", eglGetError());
		return 3;
	}
	const EGLint pb_attr[] = {
		EGL_WIDTH, 1024, EGL_HEIGHT, 1024, EGL_NONE
	};
	EGLSurface surf = eglCreatePbufferSurface(dpy, cfg, pb_attr);
	if (surf == EGL_NO_SURFACE) {
		fprintf(stderr, "eglCreatePbufferSurface failed 0x%x\n",
			eglGetError());
		return 3;
	}
	if (!eglMakeCurrent(dpy, surf, surf, ctx)) {
		fprintf(stderr, "eglMakeCurrent failed 0x%x\n", eglGetError());
		return 3;
	}

	printf("renderer: %s\n", (const char *)glGetString(GL_RENDERER));

	GLuint prog = glCreateProgram();
	glAttachShader(prog, compile(GL_VERTEX_SHADER, VS));
	glAttachShader(prog, compile(GL_FRAGMENT_SHADER, FS));
	glBindAttribLocation(prog, 0, "pos");
	glLinkProgram(prog);
	GLint linked = 0;
	glGetProgramiv(prog, GL_LINK_STATUS, &linked);
	if (!linked) {
		char log[512];
		glGetProgramInfoLog(prog, sizeof(log), NULL, log);
		fprintf(stderr, "link failed: %s\n", log);
		return 2;
	}
	glUseProgram(prog);

	static const GLfloat verts[] = {
		-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f,
		1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f,
	};
	GLuint vbo;
	glGenBuffers(1, &vbo);
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);

	GLuint fbo, tex;
	glGenFramebuffers(1, &fbo);
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1024, 1024, 0, GL_RGBA,
		     GL_UNSIGNED_BYTE, NULL);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
			       GL_TEXTURE_2D, tex, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		fprintf(stderr, "FBO incomplete 0x%x\n", glGetError());
		return 3;
	}
	glViewport(0, 0, 1024, 1024);

	struct timespec t0, t;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	long frames = 0;
	double elapsed = 0.0;
	while (elapsed < (double)seconds) {
		glDrawArrays(GL_TRIANGLES, 0, 6);
		glFinish();
		frames++;
		clock_gettime(CLOCK_MONOTONIC, &t);
		elapsed = (double)(t.tv_sec - t0.tv_sec) +
			  (double)(t.tv_nsec - t0.tv_nsec) / 1e9;
	}

	printf("frames: %ld elapsed: %.2fs fps: %.1f\n", frames, elapsed,
	       (double)frames / elapsed);

	glDeleteFramebuffers(1, &fbo);
	glDeleteTextures(1, &tex);
	glDeleteBuffers(1, &vbo);
	eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroySurface(dpy, surf);
	eglDestroyContext(dpy, ctx);
	eglTerminate(dpy);
	return 0;
}
