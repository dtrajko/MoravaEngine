#include "RHIImage2D.h"


RHIImage2D::RHIImage2D(const ImageSpecification& specification)
	: m_Specification(specification)
{
	MORAVA_CORE_VERIFY(m_Specification.Width > 0 && m_Specification.Height > 0);
}

RHIImage2D::RHIImage2D(ImageFormat format, uint32_t width, uint32_t height)
{
	m_Specification.Format = format;
	m_Specification.Width = width;
	m_Specification.Height = height;
}
