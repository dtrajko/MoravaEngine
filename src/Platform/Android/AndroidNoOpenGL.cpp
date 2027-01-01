// The names of OpenGL the older shared classes (src/Legacy, Shader/MoravaShader, Mesh/Mesh) are linked with. Every build without
// OpenGL's scenes carries those classes along and calls none of this; a desktop has a library that answers, Android has no OpenGL
// of that kind. Functions that do nothing, as the desktop's without an OpenGL window, and GLEW's pointers, which stay empty

#include <GL/glew.h>


extern "C"
{
	PFNGLACTIVETEXTUREPROC __glewActiveTexture = nullptr;
	PFNGLATTACHSHADERPROC __glewAttachShader = nullptr;
	PFNGLBINDBUFFERPROC __glewBindBuffer = nullptr;
	PFNGLBINDIMAGETEXTUREPROC __glewBindImageTexture = nullptr;
	PFNGLBINDVERTEXARRAYPROC __glewBindVertexArray = nullptr;
	PFNGLBUFFERDATAPROC __glewBufferData = nullptr;
	PFNGLCOMPILESHADERPROC __glewCompileShader = nullptr;
	PFNGLCOPYIMAGESUBDATAPROC __glewCopyImageSubData = nullptr;
	PFNGLCREATEPROGRAMPROC __glewCreateProgram = nullptr;
	PFNGLCREATESHADERPROC __glewCreateShader = nullptr;
	PFNGLDELETEBUFFERSPROC __glewDeleteBuffers = nullptr;
	PFNGLDELETEVERTEXARRAYSPROC __glewDeleteVertexArrays = nullptr;
	PFNGLDISPATCHCOMPUTEPROC __glewDispatchCompute = nullptr;
	PFNGLDRAWELEMENTSBASEVERTEXPROC __glewDrawElementsBaseVertex = nullptr;
	PFNGLENABLEVERTEXATTRIBARRAYPROC __glewEnableVertexAttribArray = nullptr;
	PFNGLGENBUFFERSPROC __glewGenBuffers = nullptr;
	PFNGLGENVERTEXARRAYSPROC __glewGenVertexArrays = nullptr;
	PFNGLGENERATETEXTUREMIPMAPPROC __glewGenerateTextureMipmap = nullptr;
	PFNGLGETPROGRAMINFOLOGPROC __glewGetProgramInfoLog = nullptr;
	PFNGLGETPROGRAMIVPROC __glewGetProgramiv = nullptr;
	PFNGLGETSHADERINFOLOGPROC __glewGetShaderInfoLog = nullptr;
	PFNGLGETSHADERIVPROC __glewGetShaderiv = nullptr;
	PFNGLGETUNIFORMLOCATIONPROC __glewGetUniformLocation = nullptr;
	PFNGLLINKPROGRAMPROC __glewLinkProgram = nullptr;
	PFNGLPROGRAMUNIFORM1FPROC __glewProgramUniform1f = nullptr;
	PFNGLSHADERSOURCEPROC __glewShaderSource = nullptr;
	PFNGLUNIFORM1FPROC __glewUniform1f = nullptr;
	PFNGLUSEPROGRAMPROC __glewUseProgram = nullptr;
	PFNGLVALIDATEPROGRAMPROC __glewValidateProgram = nullptr;
	PFNGLVERTEXATTRIBPOINTERPROC __glewVertexAttribPointer = nullptr;

	void GLAPIENTRY glBindTexture(GLenum, GLuint) {}
	void GLAPIENTRY glCullFace(GLenum) {}
	void GLAPIENTRY glDisable(GLenum) {}
	void GLAPIENTRY glDrawArrays(GLenum, GLint, GLsizei) {}
	void GLAPIENTRY glDrawElements(GLenum, GLsizei, GLenum, const void *) {}
	void GLAPIENTRY glEnable(GLenum) {}
	GLenum GLAPIENTRY glGetError() { return 0; }
	void GLAPIENTRY glLineWidth(GLfloat) {}
	void GLAPIENTRY glPointSize(GLfloat) {}
	void GLAPIENTRY glPolygonMode(GLenum, GLenum) {}
	void GLAPIENTRY glReadPixels(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) {}
	void GLAPIENTRY glStencilFunc(GLenum, GLint, GLuint) {}
	void GLAPIENTRY glStencilMask(GLuint) {}
	void GLAPIENTRY glStencilOp(GLenum, GLenum, GLenum) {}
	void GLAPIENTRY glViewport(GLint, GLint, GLsizei, GLsizei) {}
}
