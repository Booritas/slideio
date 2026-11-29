// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#pragma once

namespace slideio
{
    /**@brief the stain matrix a StainSeparation transformation separates with.
     *
     * HE, HDAB and HED are the ImageJ Colour Deconvolution built-ins ("H&E",
     * "H DAB", "H&E DAB", after Ruifrok and Johnston 2001). Custom means the
     * caller supplied the names and optical-density vectors themselves.*/
    enum class StainPreset
    {
        HE,
        HDAB,
        HED,
        Custom,
    };
}
