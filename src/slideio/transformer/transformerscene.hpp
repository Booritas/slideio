// This file is part of slideio project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution and at http://slideio.com/license.html.
#pragma once
#include "slideio/core/cvscene.hpp"
#include "transformer_def.hpp"

#if defined(_MSC_VER)
#pragma warning( push )
#pragma warning(disable: 4251)
#endif

namespace slideio
{
    class Transformation;

    class SLIDEIO_TRANSFORMER_EXPORTS TransformerScene : public CVScene
    {
    public:
        TransformerScene(std::shared_ptr<CVScene> originScene, const std::list<std::shared_ptr<Transformation>>& list);
    public:
        std::string getFilePath() const override;
        int getSceneIndex() const override;
		const std::string& getDriverId() const override;
        std::string getName() const override;
        cv::Rect getRect() const override;
        int getNumChannels() const override;
        DataType getChannelDataType(int channel) const override;
        Resolution getResolution() const override;
        double getMagnification() const override;
        Compression getCompression() const override;
        int getNumZSlices() const override;
        int getNumTFrames() const override;
        std::string getChannelName(int channel) const override;
        double getZSliceResolution() const override;
        double getTFrameResolution() const override;
        int getChannelSignificantBits(int channelIndex) const override;
        bool hasPlaneTimestamps() const override;
        double getPlaneTimestamp(int tFrame, int channel, int zSlice) const override;
        int64_t getAcquisitionTime() const override;
        std::string getRawMetadata() const override;
        ColorProfile getColorProfile() const override;
        void readResampledBlockChannelsEx(const cv::Rect& blockRect, const cv::Size& blockSize,
            const std::vector<int>& componentIndices, int zSliceIndex, int tFrameIndex,
            cv::OutputArray output) override;
        /**@brief reads a block addressed in the coordinates of a zoom level.
         *
         * A transformed scene exposes its origin's pyramid unchanged -- the
         * transformations do not alter raster geometry -- and a level read
         * reads the origin at that same level, then transforms the result.
         *
         * So a transformation's parameters are in the pixels of the level being
         * read: a blur of radius 5 covers five level-2 pixels at level 2, and
         * therefore twenty level-0 pixels' worth of tissue. That is not a new
         * decision, it is the one readResampledBlockChannels already makes --
         * TransformerTools::computeInflatedRectParams divides the inflation by
         * the requested scale, so a scaled-down read has always applied the
         * kernel at the output resolution. Reading level 2 and reading at
         * quarter scale therefore agree, which they would not if the kernel
         * were defined in level-0 pixels. The alternative -- transform at
         * level 0 and downsample -- would also make every level read fetch
         * full-resolution data, which is what a pyramid exists to avoid. */
        void readResampledLevelBlockChannelsEx(int level, const cv::Rect& levelRect,
            const cv::Size& blockSize, const std::vector<int>& componentIndices,
            int zSliceIndex, int tFrameIndex, cv::OutputArray output) override;
        std::shared_ptr<CVScene> getOriginScene() const override {
            return m_originScene;
        }
        /**@brief the same transformations over another origin.
         *
         * Built from the transformations as they were handed in, not their
         * bound forms, so each is bound afresh against @p origin -- a bound
         * ColorManagement holds an lcms2 transform compiled for one source.*/
        std::shared_ptr<CVScene> rewrapOrigin(const std::shared_ptr<CVScene>& origin) const override;
        /**@brief a transformed scene reads as concurrently as its origin does.
         *
         * Every transformation applies as a const, stateless operation over a
         * caller-supplied block, and ColorManagement's bound state -- the
         * compiled lcms2 transform -- is immutable after binding. Without this
         * override a transform silently downgraded a concurrent scene to
         * serialised reads.*/
        bool supportsConcurrentReads() const override {
            return m_originScene->supportsConcurrentReads();
        }
        /**@brief never: re-opening a transform's path yields its origin.
         *
         * getFilePath(), getDriverId() and getSceneIndex() forward the
         * origin's, so opening them again gives the untransformed origin, not
         * this scene -- a converter that re-opened it would silently write
         * raw pixels. Code wanting a copy per thread re-opens the origin
         * instead and calls rewrapOrigin() over it; failing that, it shares
         * the transform, which is safe across threads: reads go through the
         * origin's *Ex variants, the transformations are stateless const
         * operations, and a non-concurrent origin serialises every one of
         * them on its own mutex (see readSerialisationMutex()).*/
        bool canReopenByPath() const override {
            return false;
        }
    protected:
        /**@brief a transformed scene is serialised by its origin's lock, not its own.
         *
         * readResampledBlockChannelsEx reads the origin through the origin's
         * *Ex variant, which does not lock, so without this the origin is never
         * excluded: two transforms over one origin take two different mutexes,
         * and so do a transformed read and a direct read of the origin. The
         * origin is kept alive by m_originScene for this scene's whole
         * lifetime, so the reference stays valid. */
        std::mutex& readSerialisationMutex() const override {
            return serialisationMutexOf(*m_originScene);
        }
    private:
        void computeInflationValue();
        /**@brief runs the chain over sourceBlock and delivers the requested part.
         *
         * Shared by the scene-coordinate and level-coordinate read paths, which
         * differ only in the geometry they use to fetch sourceBlock from the
         * origin. Keeping the chain, the crop back out of the inflated block
         * and the channel selection in one place is what stops the two paths
         * drifting apart. */
        void applyChain(cv::Mat& sourceBlock, const cv::Point& blockPosition,
                        const cv::Size& blockSize, const std::vector<int>& componentIndices,
                        cv::OutputArray output);
    private:
        std::shared_ptr<CVScene> m_originScene;
        std::list<std::shared_ptr<Transformation>> m_transformations;
        std::list<std::shared_ptr<Transformation>> m_unboundTransformations;
        std::vector<DataType> m_channelDataTypes;
        std::vector<std::string> m_channelNames;
        int m_inflationValue;
    };
}

#if defined(_MSC_VER)
#pragma warning( pop )
#endif
