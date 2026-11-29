// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.

#include "slideio/transformer/stainseparationwrap.hpp"
#include "slideio/transformer/stainseparation.hpp"
using namespace slideio;

StainSeparationWrap::StainSeparationWrap() {
    m_filter = std::make_shared<StainSeparation>();
}

StainSeparationWrap::StainSeparationWrap(const StainSeparation& filter) {
    m_filter = std::make_shared<StainSeparation>(filter);
}

StainPreset StainSeparationWrap::getPreset() const {
    return m_filter->getPreset();
}

void StainSeparationWrap::setPreset(StainPreset preset) {
    m_filter->setPreset(preset);
}

void StainSeparationWrap::setCustomStains(const std::vector<std::string>& names,
                                          const std::vector<std::array<double, 3>>& vectors) {
    m_filter->setCustomStains(names, vectors);
}

std::vector<std::string> StainSeparationWrap::getStainNames() const {
    return m_filter->getStainNames();
}

std::vector<std::array<double, 3>> StainSeparationWrap::getStainVectors() const {
    return m_filter->getStainVectors();
}

bool StainSeparationWrap::getResidual() const {
    return m_filter->getResidual();
}

void StainSeparationWrap::setResidual(bool residual) {
    m_filter->setResidual(residual);
}

double StainSeparationWrap::getBackground() const {
    return m_filter->getBackground();
}

void StainSeparationWrap::setBackground(double background) {
    m_filter->setBackground(background);
}

TransformationType StainSeparationWrap::getType() const {
    return m_filter->getType();
}

std::shared_ptr<StainSeparation> StainSeparationWrap::getFilter() const {
    return m_filter;
}
