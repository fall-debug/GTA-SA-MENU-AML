LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := FallMenu

LOCAL_SRC_FILES := \
    main.cpp \
    imgui/imgui.cpp \
    imgui/imgui_draw.cpp \
    imgui/imgui_tables.cpp \
    imgui/imgui_widgets.cpp \
    imgui/imgui_impl_opengl3.cpp

LOCAL_C_INCLUDES := \
    $(LOCAL_PATH) \
    $(LOCAL_PATH)/mod \
    $(LOCAL_PATH)/imgui

LOCAL_CXXFLAGS += -DIMGUI_IMPL_OPENGL_ES3
LOCAL_LDLIBS := -llog -lEGL -lGLESv3 -landroid

include $(BUILD_SHARED_LIBRARY)
