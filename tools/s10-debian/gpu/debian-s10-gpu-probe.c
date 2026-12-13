#define _POSIX_C_SOURCE 200809L

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PROBE_WIDTH 64
#define PROBE_HEIGHT 64

static double elapsed_ms(const struct timespec *start, const struct timespec *end) {
    double sec = (double)(end->tv_sec - start->tv_sec);
    double nsec = (double)(end->tv_nsec - start->tv_nsec);
    return sec * 1000.0 + nsec / 1000000.0;
}

static const char *safe_str(const char *s) {
    return s ? s : "(null)";
}

static void print_trimmed_kv(const char *key, const char *val) {
    if (!val) {
        printf("%s=(null)\n", key);
        return;
    }
    size_t len = strlen(val);
    while (len > 0 && (val[len - 1] == ' ' || val[len - 1] == '\t' || val[len - 1] == '\n' || val[len - 1] == '\r')) {
        len--;
    }
    printf("%s=%.*s\n", key, (int)len, val);
}

static const char *safe_gl_str(GLenum name) {
    const GLubyte *s = glGetString(name);
    return s ? (const char *)s : "(null)";
}

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint shader = glCreateShader(type);
    if (!shader) {
        return 0;
    }
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);

    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(shader, (GLsizei)sizeof(log), NULL, log);
        fprintf(stderr, "shader compile failed (type=0x%x): %s\n", type, log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint create_program(const char *vs_src, const char *fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    if (!vs) {
        return 0;
    }
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!fs) {
        glDeleteShader(vs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    if (!prog) {
        glDeleteShader(vs);
        glDeleteShader(fs);
        return 0;
    }
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, (GLsizei)sizeof(log), NULL, log);
        fprintf(stderr, "program link failed: %s\n", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static int choose_config(EGLDisplay dpy, EGLint surface_bit, EGLConfig *out_cfg) {
    const EGLint attribs[] = {
        EGL_SURFACE_TYPE, surface_bit,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLint num_configs = 0;
    if (!eglChooseConfig(dpy, attribs, out_cfg, 1, &num_configs) || num_configs < 1) {
        return 0;
    }
    return 1;
}

static int setup_fbo(GLsizei w, GLsizei h, GLuint *out_fbo, GLuint *out_tex) {
    GLuint tex = 0;
    GLuint fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "FBO incomplete: 0x%04x\n", status);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
        return 0;
    }
    *out_fbo = fbo;
    *out_tex = tex;
    return 1;
}

static int pixel_matches_clear(const uint8_t px[4]) {
    /* Clear color: (0.10, 0.20, 0.30, 1.0) -> approx (26, 51, 77, 255) */
    return px[0] >= 15 && px[0] <= 40 &&
           px[1] >= 40 && px[1] <= 65 &&
           px[2] >= 65 && px[2] <= 95 &&
           px[3] >= 250;
}

static int pixel_matches_draw(const uint8_t px[4]) {
    /* Drawn quad color: (0.0, 1.0, 0.0, 1.0) -> (0, 255, 0, 255) */
    return px[0] <= 5 && px[1] >= 250 && px[2] <= 5 && px[3] >= 250;
}

int main(int argc, char **argv) {
    int allow_swrast = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--allow-swrast") == 0) {
            allow_swrast = 1;
        } else {
            fprintf(stderr, "Usage: %s [--allow-swrast]\n", argv[0]);
            return 2;
        }
    }

    const char *egl_platform = getenv("EGL_PLATFORM");
    printf("EGL_PLATFORM_ENV=%s\n", egl_platform ? egl_platform : "(unset)");
    printf("EGL_CLIENT_VERSION=%s\n", safe_str(eglQueryString(EGL_NO_DISPLAY, EGL_VERSION)));
    printf("EGL_CLIENT_EXTENSIONS=%s\n", safe_str(eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS)));

    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY) {
        printf("STATUS=FAIL reason=eglGetDisplay_failed err=0x%04x\n", eglGetError());
        return 1;
    }

    EGLint major = 0, minor = 0;
    if (!eglInitialize(dpy, &major, &minor)) {
        printf("STATUS=FAIL reason=eglInitialize_failed err=0x%04x\n", eglGetError());
        return 1;
    }

    int exit_code = 1;
    EGLContext ctx = EGL_NO_CONTEXT;
    EGLSurface surf = EGL_NO_SURFACE;
    GLuint fbo = 0, tex = 0, prog = 0;

    printf("EGL_INIT_VERSION=%d.%d\n", major, minor);
    print_trimmed_kv("EGL_VENDOR", eglQueryString(dpy, EGL_VENDOR));
    print_trimmed_kv("EGL_VERSION", eglQueryString(dpy, EGL_VERSION));
    print_trimmed_kv("EGL_CLIENT_APIS", eglQueryString(dpy, EGL_CLIENT_APIS));

    const char *dpy_exts = safe_str(eglQueryString(dpy, EGL_EXTENSIONS));
    printf("EGL_EXT_SURFACES=%s\n",
           strstr(dpy_exts, "EGL_KHR_surfaceless_context") ? "EGL_KHR_surfaceless_context" : "no_surfaceless_ext");

    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        printf("STATUS=FAIL reason=eglBindAPI_failed err=0x%04x\n", eglGetError());
        goto cleanup;
    }

    EGLConfig cfg = NULL;
    int use_pbuffer = 0;
    if (choose_config(dpy, EGL_PBUFFER_BIT, &cfg)) {
        use_pbuffer = 1;
    } else if (!choose_config(dpy, EGL_WINDOW_BIT, &cfg) && !choose_config(dpy, 0, &cfg)) {
        printf("STATUS=FAIL reason=eglChooseConfig_failed err=0x%04x\n", eglGetError());
        goto cleanup;
    }

    EGLint cfg_id = 0, r = 0, g = 0, b = 0, a = 0, depth = 0, stencil = 0, stype = 0, rtype = 0;
    eglGetConfigAttrib(dpy, cfg, EGL_CONFIG_ID, &cfg_id);
    eglGetConfigAttrib(dpy, cfg, EGL_RED_SIZE, &r);
    eglGetConfigAttrib(dpy, cfg, EGL_GREEN_SIZE, &g);
    eglGetConfigAttrib(dpy, cfg, EGL_BLUE_SIZE, &b);
    eglGetConfigAttrib(dpy, cfg, EGL_ALPHA_SIZE, &a);
    eglGetConfigAttrib(dpy, cfg, EGL_DEPTH_SIZE, &depth);
    eglGetConfigAttrib(dpy, cfg, EGL_STENCIL_SIZE, &stencil);
    eglGetConfigAttrib(dpy, cfg, EGL_SURFACE_TYPE, &stype);
    eglGetConfigAttrib(dpy, cfg, EGL_RENDERABLE_TYPE, &rtype);
    printf("EGL_CONFIG=id=%d rgba=%d,%d,%d,%d depth=%d stencil=%d surface_type=0x%x renderable_type=0x%x\n",
           cfg_id, r, g, b, a, depth, stencil, stype, rtype);

    const EGLint ctx_attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attribs);
    if (ctx == EGL_NO_CONTEXT) {
        printf("STATUS=FAIL reason=eglCreateContext_failed err=0x%04x\n", eglGetError());
        goto cleanup;
    }

    const char *surface_mode = "unknown";
    if (use_pbuffer) {
        const EGLint pb_attribs[] = {
            EGL_WIDTH, PROBE_WIDTH,
            EGL_HEIGHT, PROBE_HEIGHT,
            EGL_NONE
        };
        surf = eglCreatePbufferSurface(dpy, cfg, pb_attribs);
        if (surf != EGL_NO_SURFACE) {
            surface_mode = "pbuffer";
        }
    }

    if (surf != EGL_NO_SURFACE) {
        if (!eglMakeCurrent(dpy, surf, surf, ctx)) {
            printf("STATUS=FAIL reason=eglMakeCurrent_pbuffer_failed err=0x%04x\n", eglGetError());
            goto cleanup;
        }
    } else {
        if (!strstr(dpy_exts, "EGL_KHR_surfaceless_context")) {
            printf("STATUS=FAIL reason=no_pbuffer_and_no_surfaceless_context\n");
            goto cleanup;
        }
        if (!eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
            printf("STATUS=FAIL reason=eglMakeCurrent_surfaceless_failed err=0x%04x\n", eglGetError());
            goto cleanup;
        }
        surface_mode = "surfaceless-fbo";
    }
    printf("SURFACE_MODE=%s(%dx%d)\n", surface_mode, PROBE_WIDTH, PROBE_HEIGHT);

    const char *gl_vendor = safe_gl_str(GL_VENDOR);
    const char *gl_renderer = safe_gl_str(GL_RENDERER);
    const char *gl_version = safe_gl_str(GL_VERSION);
    const char *gl_sl_version = safe_gl_str(GL_SHADING_LANGUAGE_VERSION);

    printf("GL_VENDOR=%s\n", gl_vendor);
    printf("GL_RENDERER=%s\n", gl_renderer);
    printf("GL_VERSION=%s\n", gl_version);
    printf("GL_SHADING_LANGUAGE_VERSION=%s\n", gl_sl_version);

    if (strcmp(surface_mode, "surfaceless-fbo") == 0) {
        if (!setup_fbo(PROBE_WIDTH, PROBE_HEIGHT, &fbo, &tex)) {
            printf("STATUS=FAIL reason=fbo_setup_failed\n");
            goto cleanup;
        }
    }

    static const char *vs_src =
        "attribute vec2 a_pos;\n"
        "void main() {\n"
        "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
        "}\n";
    static const char *fs_src =
        "precision mediump float;\n"
        "void main() {\n"
        "    gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0);\n"
        "}\n";

    prog = create_program(vs_src, fs_src);
    if (!prog) {
        printf("STATUS=FAIL reason=shader_program_failed\n");
        goto cleanup;
    }

    static const GLfloat quad_verts[] = {
        -0.5f, -0.5f,
         0.5f, -0.5f,
        -0.5f,  0.5f,
         0.5f,  0.5f
    };

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    glViewport(0, 0, PROBE_WIDTH, PROBE_HEIGHT);
    glClearColor(0.10f, 0.20f, 0.30f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(prog);
    GLint pos_loc = glGetAttribLocation(prog, "a_pos");
    if (pos_loc < 0) {
        printf("STATUS=FAIL reason=missing_a_pos_attrib\n");
        goto cleanup;
    }
    glEnableVertexAttribArray((GLuint)pos_loc);
    glVertexAttribPointer((GLuint)pos_loc, 2, GL_FLOAT, GL_FALSE, 0, quad_verts);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray((GLuint)pos_loc);
    glFinish();

    GLenum gl_err = glGetError();
    uint8_t corner[4] = {0, 0, 0, 0};
    uint8_t center[4] = {0, 0, 0, 0};
    glReadPixels(2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, corner);
    glReadPixels(PROBE_WIDTH / 2, PROBE_HEIGHT / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, center);

    clock_gettime(CLOCK_MONOTONIC, &t1);
    GLenum read_err = glGetError();

    printf("READBACK_CORNER_RGBA=%u,%u,%u,%u\n", corner[0], corner[1], corner[2], corner[3]);
    printf("READBACK_CENTER_RGBA=%u,%u,%u,%u\n", center[0], center[1], center[2], center[3]);
    printf("FRAME_TIME_MS=%.3f\n", elapsed_ms(&t0, &t1));

    if (gl_err != GL_NO_ERROR || read_err != GL_NO_ERROR) {
        printf("STATUS=FAIL reason=gl_error draw=0x%04x read=0x%04x\n", gl_err, read_err);
        goto cleanup;
    }

    if (!pixel_matches_clear(corner) || !pixel_matches_draw(center)) {
        printf("STATUS=FAIL reason=pixel_readback_mismatch\n");
        goto cleanup;
    }

    int is_panfrost = (strstr(gl_renderer, "Panfrost") != NULL ||
                       strstr(gl_renderer, "Mali-G76") != NULL ||
                       strstr(gl_vendor, "Panfrost") != NULL);
    if (!is_panfrost && !allow_swrast) {
        printf("STATUS=FAIL reason=unexpected_non_panfrost_renderer\n");
        goto cleanup;
    }

    printf("STATUS=PASS renderer=\"%s\" surface=%s\n", gl_renderer, surface_mode);
    exit_code = 0;

cleanup:
    if (prog) {
        glDeleteProgram(prog);
    }
    if (fbo) {
        glDeleteFramebuffers(1, &fbo);
    }
    if (tex) {
        glDeleteTextures(1, &tex);
    }
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surf != EGL_NO_SURFACE) {
        eglDestroySurface(dpy, surf);
    }
    if (ctx != EGL_NO_CONTEXT) {
        eglDestroyContext(dpy, ctx);
    }
    eglTerminate(dpy);
    return exit_code;
}
