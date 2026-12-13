// Development-only offline dump of the static occlusion plane cache (not installed or packaged).
//
// Layer 1 (--meshes): runs the engine's own SceneUtil::extractOcclusionPlanes over every static NIF that
// Objects::precacheOcclusionPlanes would cache for the configured content, and writes one summary row per mesh.
// Layer 2 (--view): places each static reference of the selected exterior cells, classifies it as paged or live
// with the object paging rules, and replays the per-patch plane tests for one supplied camera pose.
// --tree/--triangles print one model's NIF hierarchy and raw triangles with the plane walker's eligibility.
//
// The audit walk, readOpaqueProperties, projectOccluderVertex and hasUsefulFootprint below are diagnostic copies of
// the anonymous-namespace code in components/sceneutil/occlusionplanes.cpp and occlusionculling.cpp. Plane selection
// itself is not copied: every plane printed here comes from SceneUtil::extractOcclusionPlanes.
// The tool only reads configuration, content and model files. It writes only to the --output directory.

#include <components/esm3/cellref.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/esmloader/esmdata.hpp>
#include <components/esmloader/lessbyid.hpp>
#include <components/esmloader/load.hpp>
#include <components/esmloader/record.hpp>
#include <components/files/collections.hpp>
#include <components/files/configurationmanager.hpp>
#include <components/files/conversion.hpp>
#include <components/misc/constants.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/nif/data.hpp>
#include <components/nif/niffile.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/platform/platform.hpp>
#include <components/resource/bgsmfilemanager.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/nifosg/nifloader.hpp>
#include <components/sceneutil/occlusionplanes.hpp>
#include <components/sceneutil/util.hpp>
#include <components/settings/settings.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/pathutil.hpp>
#include <components/vfs/registerarchives.hpp>

#include <osg/BoundingSphere>
#include <osg/Matrixd>
#include <osg/Polytope>
#include <osg/Node>
#include <osg/Vec2d>
#include <osg/Vec4d>

#include <boost/program_options.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    namespace bpo = boost::program_options;
    using StringsVector = std::vector<std::string>;

    // ---- Diagnostic copies (see file header) -------------------------------------------------------------------
    constexpr float MocNearClipPlane = 0.1f; // occlusionculling.cpp:19
    constexpr double MinPlaneWidth = 16.; // occlusionculling.cpp:29
    constexpr double MinPlaneHeight = 8.; // occlusionculling.cpp:30
    constexpr std::size_t MaxPlanesPerMesh = 16; // occlusionplanes.cpp:19

    double signedDoubleArea(const osg::Vec2d& a, const osg::Vec2d& b, const osg::Vec2d& c)
    {
        return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x());
    }

    bool projectOccluderVertex(const osg::Vec3f& vertex, const osg::Matrixd& localToClip, osg::Vec2d& projected,
        double& w)
    {
        const osg::Vec4d clip = osg::Vec4d(vertex.x(), vertex.y(), vertex.z(), 1.) * localToClip;
        if (!(clip.w() >= MocNearClipPlane && clip.z() >= -clip.w() && clip.z() <= clip.w())
            || !std::isfinite(clip.w()) || !std::isfinite(clip.x()) || !std::isfinite(clip.y()))
            return false;
        projected.set(clip.x() / clip.w(), clip.y() / clip.w());
        w = clip.w();
        return true;
    }

    bool hasUsefulFootprint(const std::array<osg::Vec2d, 4>& projected, bool pair, unsigned int width,
        unsigned int height, double& outWidthPx, double& outHeightPx, double& outAreaPx)
    {
        outWidthPx = outHeightPx = outAreaPx = 0.;
        std::array<osg::Vec2d, 8> vertices{ projected[0], projected[1], pair ? projected[3] : projected[2], projected[2] };
        unsigned int count = pair ? 4 : 3;
        for (unsigned int edge = 0; edge < 4 && count > 0; ++edge)
        {
            std::array<osg::Vec2d, 8> clipped;
            unsigned int clippedCount = 0;
            const unsigned int axis = edge / 2;
            const double sign = (edge % 2 == 0) ? 1. : -1.;
            auto fromEdge = [&](const osg::Vec2d& v) { return 1. + sign * v[axis]; };
            osg::Vec2d previous = vertices[count - 1];
            double previousDistance = fromEdge(previous);
            for (unsigned int i = 0; i < count; ++i)
            {
                const auto& current = vertices[i];
                const double distance = fromEdge(current);
                if ((distance < 0.) != (previousDistance < 0.))
                {
                    if (clippedCount == clipped.size())
                        return false;
                    clipped[clippedCount++]
                        = previous + (current - previous) * (previousDistance / (previousDistance - distance));
                }
                if (distance >= 0.)
                {
                    if (clippedCount == clipped.size())
                        return false;
                    clipped[clippedCount++] = current;
                }
                previous = current;
                previousDistance = distance;
            }
            vertices = clipped;
            count = clippedCount;
        }
        if (count < 3)
            return false;

        osg::Vec2d min(1., 1.), max(-1., -1.);
        double doubleArea = 0.;
        for (unsigned int i = 0; i < count; ++i)
        {
            min.x() = std::min(min.x(), vertices[i].x());
            min.y() = std::min(min.y(), vertices[i].y());
            max.x() = std::max(max.x(), vertices[i].x());
            max.y() = std::max(max.y(), vertices[i].y());
            if (i >= 2)
                doubleArea += signedDoubleArea(vertices[0], vertices[i - 1], vertices[i]);
        }
        outWidthPx = (max.x() - min.x()) * width * 0.5;
        outHeightPx = (max.y() - min.y()) * height * 0.5;
        outAreaPx = std::abs(doubleArea) * width * height * 0.125;
        return outWidthPx >= MinPlaneWidth && outHeightPx >= MinPlaneHeight
            && outAreaPx >= MinPlaneWidth * MinPlaneHeight;
    }

    enum class Winding
    {
        CounterClockwise,
        Clockwise,
        Both
    };

    // occlusionplanes.cpp:32-84, returning a reason instead of false.
    std::string readOpaqueProperties(const Nif::NiAVObject& node, Winding& winding)
    {
        for (const auto& property : node.mProperties)
        {
            if (property.empty())
                continue;
            if (!property->mController.empty())
                return "property-controller:" + property->mRecordName;
            switch (property->mRecordType)
            {
                case Nif::RC_NiTexturingProperty:
                case Nif::RC_NiVertexColorProperty:
                case Nif::RC_NiSpecularProperty:
                    break;
                case Nif::RC_NiMaterialProperty:
                    if (static_cast<const Nif::NiMaterialProperty&>(property.get()).mAlpha != 1.f)
                        return "material-alpha";
                    break;
                case Nif::RC_NiZBufferProperty:
                {
                    const auto& depth = static_cast<const Nif::NiZBufferProperty&>(property.get());
                    if (!depth.depthTest() || !depth.depthWrite())
                        return "zbuffer-off";
                    break;
                }
                case Nif::RC_NiStencilProperty:
                {
                    const auto& stencil = static_cast<const Nif::NiStencilProperty&>(property.get());
                    if (stencil.mEnabled)
                        return "stencil-enabled";
                    switch (stencil.mDrawMode)
                    {
                        case Nif::NiStencilProperty::DrawMode::Default:
                        case Nif::NiStencilProperty::DrawMode::CounterClockwise:
                            winding = Winding::CounterClockwise;
                            break;
                        case Nif::NiStencilProperty::DrawMode::Clockwise:
                            winding = Winding::Clockwise;
                            break;
                        case Nif::NiStencilProperty::DrawMode::Both:
                            winding = Winding::Both;
                            break;
                        default:
                            return "stencil-draw-mode";
                    }
                    break;
                }
                default:
                    return "property:" + property->mRecordName;
            }
        }
        return {};
    }

    bool isFinite(const osg::Vec3f& v)
    {
        return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
    }

    // ---- Audit walk: mirrors occlusionplanes.cpp walk()/appendCandidatePlanes() eligibility ----------------------
    struct Audit
    {
        std::size_t mEligibleTriangles = 0;
        double mEligibleArea = 0.;
        std::array<double, 6> mEligibleDirectional{};
        std::map<std::string, double> mExcludedArea;
        std::ostream* mTree = nullptr;
        std::ostream* mTriangles = nullptr;
    };

    std::string describeProperties(const Nif::NiAVObject& node)
    {
        std::string result;
        for (const auto& property : node.mProperties)
        {
            if (property.empty())
                continue;
            if (!result.empty())
                result += ',';
            result += property->mRecordName;
            if (property->mRecordType == Nif::RC_NiStencilProperty)
            {
                const auto& stencil = static_cast<const Nif::NiStencilProperty&>(property.get());
                result += "(enabled=" + std::to_string(stencil.mEnabled)
                    + " mode=" + std::to_string(static_cast<int>(stencil.mDrawMode)) + ")";
            }
            else if (property->mRecordType == Nif::RC_NiAlphaProperty)
            {
                const auto& alpha = static_cast<const Nif::NiAlphaProperty&>(property.get());
                result += "(blend=" + std::to_string(alpha.useAlphaBlending())
                    + " test=" + std::to_string(alpha.useAlphaTesting()) + ")";
            }
            else if (property->mRecordType == Nif::RC_NiMaterialProperty)
                result += "(alpha="
                    + std::to_string(static_cast<const Nif::NiMaterialProperty&>(property.get()).mAlpha) + ")";
            if (!property->mController.empty())
                result += "[controller]";
        }
        return result;
    }

    double shapeArea(const Nif::NiAVObject& node, const osg::Matrixd& transform)
    {
        if (node.mRecordType != Nif::RC_NiTriShape)
            return 0.;
        const auto& shape = static_cast<const Nif::NiTriShape&>(node);
        if (shape.mData.empty() || shape.mData->mRecordType != Nif::RC_NiTriShapeData)
            return 0.;
        const auto& data = static_cast<const Nif::NiTriShapeData&>(shape.mData.get());
        double area = 0.;
        for (std::size_t i = 0; i + 2 < data.mTriangles.size(); i += 3)
        {
            const auto a = data.mTriangles[i], b = data.mTriangles[i + 1], c = data.mTriangles[i + 2];
            if (a >= data.mVertices.size() || b >= data.mVertices.size() || c >= data.mVertices.size())
                continue;
            const osg::Vec3d pa = osg::Vec3d(data.mVertices[a]) * transform;
            const osg::Vec3d pb = osg::Vec3d(data.mVertices[b]) * transform;
            const osg::Vec3d pc = osg::Vec3d(data.mVertices[c]) * transform;
            const double cross = ((pb - pa) ^ (pc - pa)).length() * 0.5;
            if (std::isfinite(cross))
                area += cross;
        }
        return area;
    }

    double subtreeArea(const Nif::NiAVObject& node, const osg::Matrixd& parentTransform, unsigned int depth)
    {
        if (depth >= 64)
            return 0.;
        const osg::Matrixd transform = osg::Matrixd(node.mTransform.toMatrix()) * parentTransform;
        double area = shapeArea(node, transform);
        if (const auto* group = dynamic_cast<const Nif::NiNode*>(&node))
            for (const auto& child : group->mChildren)
                if (!child.empty())
                    area += subtreeArea(child.get(), transform, depth + 1);
        return area;
    }

    void writeTreeLine(Audit& audit, const Nif::NiAVObject& node, unsigned int depth, const std::string& verdict,
        const std::string& extra)
    {
        if (!audit.mTree)
            return;
        *audit.mTree << std::string(depth * 2, ' ') << node.mRecordName << " \"" << node.mName << "\""
                     << (node.isHidden() ? " hidden" : "") << (!node.mController.empty() ? " controller" : "")
                     << ((!node.mExtra.empty() || !node.mExtraList.empty()) ? " extra-data" : "");
        const std::string properties = describeProperties(node);
        if (!properties.empty())
            *audit.mTree << " props=[" << properties << "]";
        if (!extra.empty())
            *audit.mTree << ' ' << extra;
        *audit.mTree << " -> " << verdict << '\n';
    }

    void auditWalk(const Nif::NiAVObject& node, const osg::Matrixd& parentTransform, Winding winding,
        unsigned int depth, unsigned int& remainingNodes, Audit& audit, const std::string& path)
    {
        const auto exclude = [&](const std::string& reason) {
            const double area = subtreeArea(node, parentTransform, depth);
            if (area > 0.)
                audit.mExcludedArea[reason] += area;
            writeTreeLine(audit, node, depth, "excluded:" + reason, "subtree-area=" + std::to_string(area));
        };
        if (depth >= 64 || remainingNodes == 0)
            return exclude("node-limit");
        --remainingNodes;
        if (node.isHidden())
            return exclude("hidden");
        if (node.mIsBone)
            return exclude("bone");
        if (!node.mController.empty())
            return exclude("node-controller");
        if (!node.mExtra.empty() || !node.mExtraList.empty())
            return exclude("extra-data");
        if (!std::isfinite(node.mTransform.mScale) || node.mTransform.mScale <= 0.f)
            return exclude("bad-scale");
        if (depth != 0 && Misc::StringUtils::ciEqual(node.mName, "Bounding Box"))
            return exclude("bounding-box");
        if (Misc::StringUtils::ciStartsWith(node.mName, "shadow")
            || Misc::StringUtils::ciStartsWith(node.mName, "tri shadow"))
            return exclude("shadow");
        if (Misc::StringUtils::ciStartsWith(node.mName, "tri editormarker"))
            return exclude("editor-marker");
        const std::string propertyReason = readOpaqueProperties(node, winding);
        if (!propertyReason.empty())
            return exclude(propertyReason);

        const osg::Matrixd transform = osg::Matrixd(node.mTransform.toMatrix()) * parentTransform;
        if (!std::all_of(transform.ptr(), transform.ptr() + 16, [](double value) { return std::isfinite(value); }))
            return exclude("nonfinite-transform");
        const std::string nodePath = path + "/" + node.mName;
        if (node.mRecordType == Nif::RC_NiNode)
        {
            const auto& group = static_cast<const Nif::NiNode&>(node);
            if (!group.mEffects.empty())
                return exclude("node-effects");
            writeTreeLine(audit, node, depth, "walked", {});
            for (const auto& child : group.mChildren)
                if (!child.empty())
                    auditWalk(child.get(), transform, winding, depth + 1, remainingNodes, audit, nodePath);
            return;
        }
        if (node.mRecordType != Nif::RC_NiTriShape)
            return exclude("node-type:" + node.mRecordName);

        const auto& shape = static_cast<const Nif::NiTriShape&>(node);
        if (!shape.mSkin.empty())
            return exclude("skinned");
        if (!shape.mShaderProperty.empty())
            return exclude("shader-property");
        if (!shape.mAlphaProperty.empty())
            return exclude("alpha-property");
        if (shape.mData.empty() || shape.mData->mRecordType != Nif::RC_NiTriShapeData)
            return exclude("shape-data-type");

        const auto& data = static_cast<const Nif::NiTriShapeData&>(shape.mData.get());
        std::vector<osg::Vec3f> positions;
        positions.reserve(data.mVertices.size());
        osg::Vec3f bmin(1e30f, 1e30f, 1e30f), bmax(-1e30f, -1e30f, -1e30f);
        for (const osg::Vec3f& vertex : data.mVertices)
        {
            positions.emplace_back(osg::Vec3d(vertex) * transform);
            for (int i = 0; i < 3; ++i)
            {
                bmin[i] = std::min(bmin[i], positions.back()[i]);
                bmax[i] = std::max(bmax[i], positions.back()[i]);
            }
        }
        std::size_t eligible = 0, vertexAlpha = 0;
        for (std::size_t i = 0; i + 2 < data.mTriangles.size(); i += 3)
        {
            std::array<std::uint16_t, 3> indices{ data.mTriangles[i], data.mTriangles[i + 1], data.mTriangles[i + 2] };
            bool invalid = false, alpha = false;
            for (const auto index : indices)
            {
                if (index >= positions.size() || !isFinite(positions[index]))
                    invalid = true;
                else if (!data.mColors.empty() && (index >= data.mColors.size() || data.mColors[index].a() != 1.f))
                    alpha = true;
            }
            if (invalid)
                continue;
            if (winding == Winding::Clockwise)
                std::swap(indices[1], indices[2]);
            const osg::Vec3d a(positions[indices[0]]), b(positions[indices[1]]), c(positions[indices[2]]);
            const osg::Vec3d areaNormal = ((b - a) ^ (c - a)) * 0.5;
            const double area = areaNormal.length();
            if (!std::isfinite(area) || area <= 0.)
                continue;
            if (alpha)
            {
                ++vertexAlpha;
                audit.mExcludedArea["vertex-alpha"] += area;
            }
            else
            {
                ++eligible;
                ++audit.mEligibleTriangles;
                audit.mEligibleArea += area;
                for (unsigned int axis = 0; axis < 3; ++axis)
                {
                    const double component = areaNormal[axis];
                    audit.mEligibleDirectional[axis * 2]
                        += winding == Winding::Both ? std::abs(component) : std::max(0., component);
                    audit.mEligibleDirectional[axis * 2 + 1]
                        += winding == Winding::Both ? std::abs(component) : std::max(0., -component);
                }
            }
            if (audit.mTriangles)
            {
                const osg::Vec3d n = areaNormal / area;
                *audit.mTriangles << nodePath << '\t' << (alpha ? "vertex-alpha" : "eligible") << '\t'
                                  << (winding == Winding::Both) << '\t' << area * 2.;
                for (const auto& p : { a, b, c })
                    *audit.mTriangles << '\t' << p.x() << '\t' << p.y() << '\t' << p.z();
                *audit.mTriangles << '\t' << n.x() << '\t' << n.y() << '\t' << n.z() << '\n';
            }
        }
        std::ostringstream extra;
        extra << "vertices=" << data.mVertices.size() << " triangles=" << data.mTriangles.size() / 3
              << " eligible=" << eligible << " vertex-alpha=" << vertexAlpha << " colors=" << !data.mColors.empty()
              << " winding=" << static_cast<int>(winding) << " bounds=(" << bmin.x() << ',' << bmin.y() << ','
              << bmin.z() << ")-(" << bmax.x() << ',' << bmax.y() << ',' << bmax.z() << ')';
        writeTreeLine(audit, node, depth, "candidate-shape", extra.str());
    }

    Audit auditFile(const Nif::NIFFile& file, std::ostream* tree, std::ostream* triangles)
    {
        Audit audit;
        audit.mTree = tree;
        audit.mTriangles = triangles;
        unsigned int remainingNodes = 65536;
        for (const auto* root : file.mRoots)
            if (const auto* node = dynamic_cast<const Nif::NiAVObject*>(root))
                auditWalk(*node, osg::Matrixd::identity(), Winding::CounterClockwise, 0, remainingNodes, audit, {});
        return audit;
    }

    double planeArea(const SceneUtil::OcclusionPlane& plane)
    {
        const auto triArea = [](const osg::Vec3f& a, const osg::Vec3f& b, const osg::Vec3f& c) {
            return ((osg::Vec3d(b) - osg::Vec3d(a)) ^ (osg::Vec3d(c) - osg::Vec3d(a))).length() * 0.5;
        };
        double area = triArea(plane.mVertices[0], plane.mVertices[1], plane.mVertices[2]);
        if (plane.mHasSecondTriangle)
            area += triArea(plane.mVertices[2], plane.mVertices[1], plane.mVertices[3]);
        return area;
    }

    const std::array<osg::Vec3d, 6> Axes{ osg::Vec3d(1, 0, 0), osg::Vec3d(-1, 0, 0), osg::Vec3d(0, 1, 0),
        osg::Vec3d(0, -1, 0), osg::Vec3d(0, 0, 1), osg::Vec3d(0, 0, -1) };
    const std::array<const char*, 6> AxisNames{ "+x", "-x", "+y", "-y", "+z", "-z" };

    struct MeshResult
    {
        std::string mStatus;
        Nif::NIFFilePtr mFile;
        osg::ref_ptr<SceneUtil::OcclusionPlaneSet> mPlanes;
    };

    // Mirrors the per-mesh work in Objects::precacheOcclusionPlanes for one path.
    MeshResult loadPlanes(const VFS::Manager& vfs, const Resource::NifFileManager& nifManager,
        const VFS::Path::Normalized& mesh)
    {
        MeshResult result;
        if (!vfs.exists(mesh))
        {
            result.mStatus = "missing";
            return result;
        }
        try
        {
            result.mFile = nifManager.loadUncached(mesh);
        }
        catch (const std::exception&)
        {
            result.mStatus = "failed";
            return result;
        }
        std::vector<SceneUtil::OcclusionMeshTriangle> supplement;
        auto planes = SceneUtil::extractOcclusionPlanes(*result.mFile, &supplement);
        if (planes.empty() || result.mFile->mHash.empty())
        {
            result.mStatus = (result.mFile->mVersion != Nif::NIFFile::VER_MW || result.mFile->mUseSkinning)
                ? "unsupported-version-or-skinned"
                : "no-planes";
            return result;
        }
        result.mPlanes = new SceneUtil::OcclusionPlaneSet;
        result.mPlanes->mFileHash = result.mFile->mHash;
        result.mPlanes->mPlanes = std::move(planes);
        result.mPlanes->mSupplementalTriangles = std::move(supplement);
        result.mPlanes->computeDirectionalArea();
        result.mStatus = "ok";
        return result;
    }

    std::string formatReasons(const std::map<std::string, double>& reasons)
    {
        std::vector<std::pair<std::string, double>> sorted(reasons.begin(), reasons.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& l, const auto& r) { return l.second > r.second; });
        std::string result;
        for (const auto& [reason, area] : sorted)
        {
            if (!result.empty())
                result += ';';
            result += reason + ':' + std::to_string(static_cast<long long>(std::llround(area)));
        }
        return result;
    }

    std::vector<VFS::Path::Normalized> collectStaticMeshes(const EsmLoader::EsmData& esmData)
    {
        std::set<VFS::Path::Normalized> meshes;
        for (const ESM::Static& record : esmData.mStatics)
        {
            if (record.mModel.empty() || Misc::ResourceHelpers::isHiddenMarker(record.mId))
                continue;
            auto path = Misc::ResourceHelpers::correctMeshPath(record.mModel.getNormalized());
            if (Misc::StringUtils::ciEndsWith(path.value(), ".nif"))
                meshes.insert(std::move(path));
        }
        return { meshes.begin(), meshes.end() };
    }

    void runMeshes(const VFS::Manager& vfs, const Resource::NifFileManager& nifManager,
        const EsmLoader::EsmData& esmData, const std::filesystem::path& output)
    {
        const auto meshes = collectStaticMeshes(esmData);
        std::cout << "meshes: " << meshes.size() << " static NIF paths (precache logged 23615 in the reference run)\n";
        std::ofstream out(output / "meshes.tsv");
        out << std::setprecision(6);
        out << "model\tstatus\tplanes\tpairs\ttwo_sided\tsupplemental\tat_cap\tkept_area\teligible_triangles\t"
               "eligible_area\tkept_over_eligible";
        for (const char* axis : AxisNames)
            out << "\tkept_" << axis << "\teligible_" << axis;
        out << "\tworst_side_ratio\tworst_side\texcluded_area_by_reason\n";

        std::map<std::string, std::size_t> statusCounts;
        std::map<std::string, std::size_t> meshesByTopReason;
        std::size_t atCap = 0, okCount = 0, planeTotal = 0;
        std::vector<double> worstRatios;
        for (const auto& mesh : meshes)
        {
            MeshResult result = loadPlanes(vfs, nifManager, mesh);
            ++statusCounts[result.mStatus];
            Audit audit;
            if (result.mFile)
                audit = auditFile(*result.mFile, nullptr, nullptr);
            std::size_t planes = 0, pairs = 0, twoSided = 0, supplemental = 0;
            double keptArea = 0.;
            std::array<double, 6> kept{};
            if (result.mPlanes)
            {
                planes = result.mPlanes->mPlanes.size();
                supplemental = result.mPlanes->mSupplementalTriangles.size();
                for (const auto& plane : result.mPlanes->mPlanes)
                {
                    pairs += plane.mHasSecondTriangle;
                    twoSided += plane.mTwoSided;
                    keptArea += planeArea(plane);
                }
                for (std::size_t i = 0; i < Axes.size(); ++i)
                    kept[i] = result.mPlanes->directionalArea(Axes[i]);
                ++okCount;
                planeTotal += planes;
                atCap += planes >= MaxPlanesPerMesh;
            }
            // Worst horizontal side among sides carrying at least 10% of the horizontal eligible area.
            double horizontal = 0.;
            for (std::size_t i = 0; i < 4; ++i)
                horizontal += audit.mEligibleDirectional[i];
            double worst = -1.;
            std::string worstSide;
            for (std::size_t i = 0; i < 4 && horizontal > 0.; ++i)
            {
                if (audit.mEligibleDirectional[i] < horizontal * 0.1)
                    continue;
                const double ratio = kept[i] / audit.mEligibleDirectional[i];
                if (worst < 0. || ratio < worst)
                {
                    worst = ratio;
                    worstSide = AxisNames[i];
                }
            }
            if (worst >= 0. && result.mPlanes)
                worstRatios.push_back(worst);
            if (!result.mPlanes && !audit.mExcludedArea.empty())
            {
                const auto top = std::max_element(audit.mExcludedArea.begin(), audit.mExcludedArea.end(),
                    [](const auto& l, const auto& r) { return l.second < r.second; });
                ++meshesByTopReason[top->first];
            }

            out << mesh.value() << '\t' << result.mStatus << '\t' << planes << '\t' << pairs << '\t' << twoSided
                << '\t' << supplemental << '\t' << (planes >= MaxPlanesPerMesh) << '\t' << keptArea << '\t'
                << audit.mEligibleTriangles << '\t' << audit.mEligibleArea << '\t'
                << (audit.mEligibleArea > 0. ? keptArea / audit.mEligibleArea : 0.);
            for (std::size_t i = 0; i < Axes.size(); ++i)
                out << '\t' << kept[i] << '\t' << audit.mEligibleDirectional[i];
            out << '\t' << worst << '\t' << worstSide << '\t' << formatReasons(audit.mExcludedArea) << '\n';
        }

        std::cout << "status:";
        for (const auto& [status, count] : statusCounts)
            std::cout << ' ' << status << '=' << count;
        std::cout << "\nmeshes-with-planes=" << okCount << " patches=" << planeTotal << " at-cap=" << atCap << '\n';
        if (!worstRatios.empty())
        {
            std::sort(worstRatios.begin(), worstRatios.end());
            const auto q = [&](double p) { return worstRatios[static_cast<std::size_t>(p * (worstRatios.size() - 1))]; };
            std::cout << "worst-side kept/eligible ratio quartiles: p10=" << q(0.1) << " p25=" << q(0.25)
                      << " median=" << q(0.5) << " p75=" << q(0.75) << " p90=" << q(0.9) << '\n';
        }
        std::cout << "meshes without planes, by largest excluded-area reason:";
        for (const auto& [reason, count] : meshesByTopReason)
            std::cout << ' ' << reason << '=' << count;
        std::cout << '\n';
    }

    // ---- Layer 2 -------------------------------------------------------------------------------------------------
    struct View
    {
        osg::Vec3d mEye;
        osg::Vec3d mForward;
        double mFovY = 60.;
        double mAspect = 2560. / 1440.;
        double mNear = 1.;
        double mFar = 16424.;
        unsigned int mWidth = 1024;
        unsigned int mHeight = 512;
        int mCellRadius = 1;
        std::optional<std::array<double, 4>> mTargetNdc;
    };

    osg::Vec3d parseVec3(const std::string& text)
    {
        osg::Vec3d result;
        char comma1 = 0, comma2 = 0;
        std::istringstream stream(text);
        if (!(stream >> result.x() >> comma1 >> result.y() >> comma2 >> result.z()) || comma1 != ',' || comma2 != ',')
            throw std::runtime_error("Expected x,y,z: " + text);
        return result;
    }

    bool insideTriangle(const osg::Vec2d& p, const osg::Vec2d& a, const osg::Vec2d& b, const osg::Vec2d& c)
    {
        const double d1 = signedDoubleArea(a, b, p), d2 = signedDoubleArea(b, c, p), d3 = signedDoubleArea(c, a, p);
        const bool hasNeg = d1 < 0 || d2 < 0 || d3 < 0, hasPos = d1 > 0 || d2 > 0 || d3 > 0;
        return !(hasNeg && hasPos);
    }

    ESM::RecNameInts getType(const EsmLoader::EsmData& esmData, const ESM::RefId& refId)
    {
        const auto it = std::lower_bound(
            esmData.mRefIdTypes.begin(), esmData.mRefIdTypes.end(), refId, EsmLoader::LessById{});
        if (it == esmData.mRefIdTypes.end() || it->mId != refId)
            return {};
        return it->mType;
    }

    struct CellRef
    {
        ESM::RefNum mRefNum;
        ESM::RefId mRefId;
        float mScale;
        ESM::Position mPos;
        int mCellX;
        int mCellY;
    };

    // Same merge as apps/navmeshtool/worldspacedata.cpp loadCellRefs: later content overrides by RefNum.
    std::vector<CellRef> loadCellRefs(const ESM::Cell& cell, ESM::ReadersCache& readers)
    {
        std::vector<EsmLoader::Record<CellRef>> refs;
        for (std::size_t i = 0; i < cell.mContextList.size(); ++i)
        {
            ESM::ReadersCache::BusyItem reader = readers.get(static_cast<std::size_t>(cell.mContextList[i].index));
            cell.restore(*reader, static_cast<int>(i));
            ESM::CellRef ref;
            bool deleted = false;
            while (ESM::Cell::getNextRef(*reader, ref, deleted))
                refs.emplace_back(deleted,
                    CellRef{ ref.mRefNum, std::move(ref.mRefID), ref.mScale, ref.mPos, cell.mData.mX, cell.mData.mY });
        }
        const auto getKey = [](const EsmLoader::Record<CellRef>& v) -> ESM::RefNum { return v.mValue.mRefNum; };
        return EsmLoader::prepareRecords(refs, getKey);
    }

    void runView(const VFS::Manager& vfs, const Resource::NifFileManager& nifManager,
        Resource::ImageManager& imageManager, Resource::BgsmFileManager& bgsmManager,
        const EsmLoader::EsmData& esmData, ESM::ReadersCache& readers,
        const View& view, const std::filesystem::path& output)
    {
        const osg::Vec3d forward = view.mForward / view.mForward.length();
        const osg::Matrixd viewMatrix = osg::Matrixd::lookAt(view.mEye, view.mEye + forward, osg::Vec3d(0, 0, 1));
        const osg::Matrixd projection = osg::Matrixd::perspective(view.mFovY, view.mAspect, view.mNear, view.mFar);
        const osg::Matrixd viewProjection = viewMatrix * projection;
        const int cellSize = Constants::CellSizeInUnits;
        const int cameraCellX = static_cast<int>(std::floor(view.mEye.x() / cellSize));
        const int cameraCellY = static_cast<int>(std::floor(view.mEye.y() / cellSize));
        std::cout << "view: camera cell " << cameraCellX << ',' << cameraCellY << " active grid radius 1, listing radius "
                  << view.mCellRadius << '\n';

        std::vector<CellRef> refs;
        for (const ESM::Cell& cell : esmData.mCells)
        {
            if (!cell.isExterior() || std::abs(cell.mData.mX - cameraCellX) > view.mCellRadius
                || std::abs(cell.mData.mY - cameraCellY) > view.mCellRadius)
                continue;
            auto cellRefs = loadCellRefs(cell, readers);
            refs.insert(refs.end(), std::make_move_iterator(cellRefs.begin()), std::make_move_iterator(cellRefs.end()));
        }

        std::map<VFS::Path::Normalized, MeshResult> meshCache;
        struct NodeInfo
        {
            std::string mPaging;
            osg::BoundingSphere mBound;
            bool mHasBound = false;
        };
        std::map<VFS::Path::Normalized, NodeInfo> nodeCache;
        osg::Polytope frustum;
        frustum.setToUnitFrustum();
        frustum.transformProvidingInverse(viewProjection);
        std::ofstream objects(output / "view-objects.tsv");
        std::ofstream patches(output / "view-patches.tsv");
        objects << std::setprecision(8);
        patches << std::setprecision(8);
        objects << "ref\tid\ttype\tcell\tdistance\tcategory\tmodel\tplanes\tsupplemental\tsubmitted\tdepth_clip\tfacing\t"
                   "winding\tfootprint\tpatches_touching_target\tbest_target_samples\tpos_x\tpos_y\tpos_z\trot_z_deg\t"
                   "scale\n";
        patches << "ref\tid\tcategory\tpatch\tresult\tpair\ttwo_sided\tworld_area\tw_min\tw_max\tfoot_w_px\t"
                   "foot_h_px\tfoot_area_px\ttarget_samples\tndc\tworld_vertices\n";

        std::map<std::string, std::array<std::size_t, 6>> totals; // category -> sources, attempts, submitted, ...
        for (const CellRef& ref : refs)
        {
            const ESM::RecNameInts type = getType(esmData, ref.mRefId);
            if (type != ESM::REC_STAT)
                continue;
            if (Misc::ResourceHelpers::isHiddenMarker(ref.mRefId))
                continue;
            const VFS::Path::NormalizedView rawModel = EsmLoader::getModel(esmData, ref.mRefId, type);
            if (rawModel.empty())
                continue;
            const VFS::Path::Normalized model = Misc::ResourceHelpers::correctMeshPath(rawModel);
            const bool activeGrid
                = std::abs(ref.mCellX - cameraCellX) <= 1 && std::abs(ref.mCellY - cameraCellY) <= 1;

            auto meshIt = meshCache.find(model);
            if (meshIt == meshCache.end())
                meshIt = meshCache.emplace(model, loadPlanes(vfs, nifManager, model)).first;
            const MeshResult& mesh = meshIt->second;

            auto nodeIt = nodeCache.find(model);
            if (nodeIt == nodeCache.end())
            {
                // objectpaging.cpp:1147-1157: these stay live instead of being merged into the chunk. The labels and
                // update callbacks come from the NIF loader; SceneManager's shader step needs a GL context.
                NodeInfo info;
                info.mPaging = "paged";
                if (!mesh.mFile)
                    info.mPaging = "model-" + mesh.mStatus;
                else
                {
                    try
                    {
                        osg::ref_ptr<osg::Node> node = NifOsg::Loader::load(*mesh.mFile, &imageManager, &bgsmManager);
                        info.mBound = node->getBound();
                        info.mHasBound = info.mBound.valid();
                        if (node->getNumChildrenRequiringUpdateTraversal() > 0)
                            info.mPaging = "live:update-traversal";
                        else if (SceneUtil::hasUserDescription(node.get(), Constants::NightDayLabel))
                            info.mPaging = "live:night-day";
                        else if (SceneUtil::hasUserDescription(node.get(), Constants::HerbalismLabel))
                            info.mPaging = "live:herbalism";
                    }
                    catch (const std::exception& e)
                    {
                        info.mPaging = std::string("load-error:") + e.what();
                    }
                }
                nodeIt = nodeCache.emplace(model, std::move(info)).first;
            }
            const NodeInfo& nodeInfo = nodeIt->second;
            std::string category = activeGrid ? nodeInfo.mPaging : "distant-chunk";

            const osg::Vec3d position(ref.mPos.pos[0], ref.mPos.pos[1], ref.mPos.pos[2]);
            const osg::Matrixd localToWorld = osg::Matrixd::scale(ref.mScale, ref.mScale, ref.mScale)
                * osg::Matrixd::rotate(Misc::Convert::makeOsgQuat(ref.mPos)) * osg::Matrixd::translate(position);
            const osg::Matrixd localToClip = localToWorld * viewProjection;
            // CullingSet::isCulled(const osg::Node&) tests the node's bounding sphere against the view frustum.
            bool inFrustum = false;
            if (nodeInfo.mHasBound)
            {
                const osg::BoundingSphere worldBound(
                    nodeInfo.mBound.center() * localToWorld, nodeInfo.mBound.radius() * ref.mScale);
                inFrustum = frustum.contains(worldBound);
            }
            if (!inFrustum)
                category += "|outside-frustum";

            std::size_t submitted = 0, depthClip = 0, facing = 0, winding = 0, footprint = 0, touching = 0;
            unsigned int bestSamples = 0;
            const std::string refText = ref.mRefNum.toString();
            const std::string idText = ref.mRefId.serializeText();
            if (mesh.mPlanes && activeGrid)
            {
                std::size_t index = 0;
                for (const auto& plane : mesh.mPlanes->mPlanes)
                {
                    const unsigned int vertexCount = plane.mHasSecondTriangle ? 4 : 3;
                    std::array<osg::Vec2d, 4> projected{};
                    std::array<double, 4> ws{};
                    bool withinDepthClip = true;
                    for (unsigned int i = 0; i < vertexCount; ++i)
                        if (!projectOccluderVertex(plane.mVertices[i], localToClip, projected[i], ws[i]))
                            withinDepthClip = false;
                    std::string result;
                    double footW = 0., footH = 0., footA = 0.;
                    unsigned int samples = 0;
                    if (!withinDepthClip)
                    {
                        result = "depth-clip";
                        ++depthClip;
                    }
                    else
                    {
                        const double area = signedDoubleArea(projected[0], projected[1], projected[2]);
                        const bool footprintOk = hasUsefulFootprint(
                            projected, plane.mHasSecondTriangle, view.mWidth, view.mHeight, footW, footH, footA);
                        if (area == 0. || (area < 0. && !plane.mTwoSided))
                        {
                            result = "facing-or-degenerate";
                            ++facing;
                        }
                        else if (plane.mHasSecondTriangle
                            && area * signedDoubleArea(projected[2], projected[1], projected[3]) <= 0.)
                        {
                            result = "winding";
                            ++winding;
                        }
                        else if (!footprintOk)
                        {
                            result = "footprint";
                            ++footprint;
                        }
                        else
                        {
                            result = "submitted";
                            ++submitted;
                        }
                        if (view.mTargetNdc)
                        {
                            const auto& t = *view.mTargetNdc;
                            const std::array<osg::Vec2d, 5> points{ osg::Vec2d(t[0], t[1]), osg::Vec2d(t[2], t[1]),
                                osg::Vec2d(t[0], t[3]), osg::Vec2d(t[2], t[3]),
                                osg::Vec2d((t[0] + t[2]) / 2, (t[1] + t[3]) / 2) };
                            for (const auto& p : points)
                                if (insideTriangle(p, projected[0], projected[1], projected[2])
                                    || (plane.mHasSecondTriangle
                                        && insideTriangle(p, projected[2], projected[1], projected[3])))
                                    ++samples;
                            if (samples > 0)
                                ++touching;
                            if (result == "submitted")
                                bestSamples = std::max(bestSamples, samples);
                        }
                    }
                    double wMin = 1e30, wMax = -1e30;
                    std::ostringstream ndc, world;
                    ndc << std::setprecision(5);
                    world << std::setprecision(7);
                    for (unsigned int i = 0; i < vertexCount; ++i)
                    {
                        const osg::Vec3d p = osg::Vec3d(plane.mVertices[i]) * localToWorld;
                        const osg::Vec4d clip = osg::Vec4d(p, 1.) * viewProjection;
                        wMin = std::min(wMin, clip.w());
                        wMax = std::max(wMax, clip.w());
                        ndc << (i ? " " : "") << clip.x() / clip.w() << '/' << clip.y() / clip.w();
                        world << (i ? " " : "") << p.x() << ',' << p.y() << ',' << p.z();
                    }
                    patches << refText << '\t' << idText << '\t' << category << '\t' << index++ << '\t' << result
                            << '\t' << plane.mHasSecondTriangle << '\t' << plane.mTwoSided << '\t'
                            << planeArea(plane) * ref.mScale * ref.mScale << '\t' << wMin << '\t' << wMax << '\t'
                            << footW << '\t' << footH << '\t' << footA << '\t' << samples << '\t' << ndc.str() << '\t'
                            << world.str() << '\n';
                }
                auto& total = totals[category];
                total[0] += 1;
                total[1] += mesh.mPlanes->mPlanes.size();
                total[2] += submitted;
                total[3] += depthClip;
                total[4] += facing;
                total[5] += footprint;
            }
            else if (!mesh.mPlanes)
                category += "/no-plane-set:" + mesh.mStatus;

            objects << refText << '\t' << idText << '\t' << "STAT" << '\t' << ref.mCellX << ',' << ref.mCellY << '\t'
                    << (position - view.mEye).length() << '\t' << category << '\t' << model.value() << '\t'
                    << (mesh.mPlanes ? mesh.mPlanes->mPlanes.size() : 0) << '\t'
                    << (mesh.mPlanes ? mesh.mPlanes->mSupplementalTriangles.size() : 0) << '\t' << submitted << '\t'
                    << depthClip << '\t' << facing << '\t' << winding << '\t' << footprint << '\t' << touching << '\t'
                    << bestSamples << '\t' << position.x() << '\t' << position.y() << '\t' << position.z() << '\t'
                    << osg::RadiansToDegrees(ref.mPos.rot[2]) << '\t' << ref.mScale << '\n';
        }
        std::cout << "view refs read: " << refs.size() << '\n';
        for (const auto& [category, t] : totals)
            std::cout << "  " << category << ": sources=" << t[0] << " attempts=" << t[1] << " submitted=" << t[2]
                      << " depth-clip=" << t[3] << " facing=" << t[4] << " footprint=" << t[5] << '\n';
    }

    void runModel(const VFS::Manager& vfs, const Resource::NifFileManager& nifManager, const std::string& modelText,
        const std::filesystem::path& output)
    {
        const VFS::Path::Normalized model = Misc::ResourceHelpers::correctMeshPath(VFS::Path::toNormalized(modelText));
        MeshResult mesh = loadPlanes(vfs, nifManager, model);
        std::string safe = model.value();
        std::replace(safe.begin(), safe.end(), '/', '_');
        std::ofstream tree(output / ("tree-" + safe + ".txt"));
        std::ofstream triangles(output / ("triangles-" + safe + ".tsv"));
        tree << "model " << model.value() << " archive " << (vfs.exists(model) ? vfs.getArchive(model) : "-")
             << " status " << mesh.mStatus << '\n';
        if (!mesh.mFile)
            return;
        triangles << std::setprecision(7) << "node_path\tstate\ttwo_sided\tdouble_area\tax\tay\taz\tbx\tby\tbz\tcx\tcy"
                                             "\tcz\tnx\tny\tnz\n";
        tree << std::setprecision(7);
        const Audit audit = auditFile(*mesh.mFile, &tree, &triangles);
        tree << "eligible triangles=" << audit.mEligibleTriangles << " area=" << audit.mEligibleArea
             << " excluded=" << formatReasons(audit.mExcludedArea) << '\n';
        if (!mesh.mPlanes)
            return;
        tree << "selected planes (extractOcclusionPlanes):\n";
        std::size_t index = 0;
        for (const auto& plane : mesh.mPlanes->mPlanes)
        {
            const osg::Vec3d a(plane.mVertices[0]), b(plane.mVertices[1]), c(plane.mVertices[2]);
            osg::Vec3d normal = (b - a) ^ (c - a);
            normal.normalize();
            tree << "  plane " << index++ << " pair=" << plane.mHasSecondTriangle << " two-sided=" << plane.mTwoSided
                 << " area=" << planeArea(plane) << " normal=(" << normal.x() << ',' << normal.y() << ','
                 << normal.z() << ") vertices=";
            for (unsigned int i = 0; i < (plane.mHasSecondTriangle ? 4u : 3u); ++i)
                tree << " (" << plane.mVertices[i].x() << ',' << plane.mVertices[i].y() << ','
                     << plane.mVertices[i].z() << ')';
            tree << '\n';
        }
        tree << "supplemental triangles=" << mesh.mPlanes->mSupplementalTriangles.size() << '\n';
        for (std::size_t i = 0; i < Axes.size(); ++i)
            tree << "  facing " << AxisNames[i] << ": kept=" << mesh.mPlanes->directionalArea(Axes[i])
                 << " eligible=" << audit.mEligibleDirectional[i] << '\n';
        std::cout << "model " << model.value() << ": " << mesh.mStatus << ", planes "
                  << mesh.mPlanes->mPlanes.size() << '\n';
    }

    int run(int argc, char* argv[])
    {
        Platform::init();

        bpo::options_description desc("Offline occlusion plane dump (development only)");
        auto addOption = desc.add_options();
        addOption("help", "print help message");
        addOption("data",
            bpo::value<Files::MaybeQuotedPathContainer>()
                ->default_value(Files::MaybeQuotedPathContainer(), "data")
                ->multitoken()
                ->composing(),
            "data directories");
        addOption("data-local",
            bpo::value<Files::MaybeQuotedPathContainer::value_type>()->default_value(
                Files::MaybeQuotedPathContainer::value_type(), ""),
            "local data directory");
        addOption("fallback-archive",
            bpo::value<StringsVector>()->default_value(StringsVector(), "fallback-archive")->multitoken()->composing(),
            "fallback archives");
        addOption("content", bpo::value<StringsVector>()->default_value(StringsVector(), "")->multitoken()->composing(),
            "content files");
        addOption("encoding", bpo::value<std::string>()->default_value("win1252"), "content encoding");
        addOption("output", bpo::value<std::string>(), "output directory (must exist)");
        addOption("meshes", bpo::bool_switch(), "layer 1: summarize every cached static mesh");
        addOption("view", bpo::bool_switch(), "layer 2: replay plane tests for one camera pose");
        addOption("eye", bpo::value<std::string>(), "camera position x,y,z");
        addOption("forward", bpo::value<std::string>(), "camera forward x,y,z");
        addOption("fovy", bpo::value<double>()->default_value(60.), "vertical field of view in degrees");
        addOption("aspect", bpo::value<double>()->default_value(2560. / 1440.), "aspect ratio");
        addOption("near", bpo::value<double>()->default_value(1.), "near clip");
        addOption("far", bpo::value<double>()->default_value(16424.), "far clip");
        addOption("buffer-width", bpo::value<unsigned int>()->default_value(1024), "occlusion buffer width");
        addOption("buffer-height", bpo::value<unsigned int>()->default_value(512), "occlusion buffer height");
        addOption("cell-radius", bpo::value<int>()->default_value(1), "exterior cells listed around the camera");
        addOption("target-ndc", bpo::value<std::string>(), "target rect minx,miny,maxx,maxy in NDC");
        addOption("model", bpo::value<StringsVector>()->multitoken()->composing(), "model(s) for tree/triangle dump");
        Files::ConfigurationManager::addCommonOptions(desc);

        bpo::variables_map variables;
        bpo::store(bpo::command_line_parser(argc, argv).options(desc).allow_unregistered().run(), variables);
        bpo::notify(variables);
        if (variables.count("help") || !variables.count("output"))
        {
            std::cout << desc << '\n';
            return variables.count("help") ? 0 : 1;
        }

        Files::ConfigurationManager config;
        config.processPaths(variables, std::filesystem::current_path());
        config.readConfiguration(variables, desc);
        for (const auto& path : config.getActiveConfigPaths())
            std::cout << "config: " << Files::pathToUnicodeString(path) << '\n';

        const std::filesystem::path output = Files::pathFromUnicodeString(variables["output"].as<std::string>());
        if (!std::filesystem::is_directory(output))
            throw std::runtime_error("Output directory does not exist");

        const std::string encoding(variables["encoding"].as<std::string>());
        ToUTF8::Utf8Encoder encoder(ToUTF8::calculateEncoding(encoding));

        Files::PathContainer dataDirs(asPathContainer(variables["data"].as<Files::MaybeQuotedPathContainer>()));
        auto local = variables["data-local"].as<Files::MaybeQuotedPathContainer::value_type>();
        if (!local.empty())
            dataDirs.push_back(std::move(local));
        config.filterOutNonExistingPaths(dataDirs);
        const auto& resDir = variables["resources"].as<Files::MaybeQuotedPath>();
        dataDirs.insert(dataDirs.begin(), resDir / "vfs");
        std::cout << "data directories: " << dataDirs.size() << " (first " << Files::pathToUnicodeString(dataDirs.front())
                  << ", last " << Files::pathToUnicodeString(dataDirs.back()) << ")\n";
        const Files::Collections fileCollections(dataDirs);
        const auto& archives = variables["fallback-archive"].as<StringsVector>();
        StringsVector contentFiles{ "builtin.omwscripts" };
        const auto& configContent = variables["content"].as<StringsVector>();
        contentFiles.insert(contentFiles.end(), configContent.begin(), configContent.end());
        std::cout << "content files: " << contentFiles.size() << " (index 0 builtin.omwscripts)\n";

        VFS::Manager vfs;
        VFS::registerArchives(&vfs, fileCollections, archives, true, &encoder.getStatelessEncoder());
        Settings::Manager::load(config);

        ESM::ReadersCache readers;
        EsmLoader::Query query;
        query.mLoadActivators = true;
        query.mLoadCells = variables["view"].as<bool>();
        query.mLoadContainers = true;
        query.mLoadDoors = true;
        query.mLoadStatics = true;
        const EsmLoader::EsmData esmData = EsmLoader::loadEsmData(query, contentFiles, fileCollections, readers, &encoder);

        Resource::NifFileManager nifManager(&vfs, &encoder.getStatelessEncoder());

        if (!variables["model"].empty())
            for (const auto& model : variables["model"].as<StringsVector>())
                runModel(vfs, nifManager, model, output);

        if (variables["meshes"].as<bool>())
            runMeshes(vfs, nifManager, esmData, output);

        if (variables["view"].as<bool>())
        {
            if (variables["eye"].empty() || variables["forward"].empty())
                throw std::runtime_error("--view needs --eye and --forward");
            View view;
            view.mEye = parseVec3(variables["eye"].as<std::string>());
            view.mForward = parseVec3(variables["forward"].as<std::string>());
            view.mFovY = variables["fovy"].as<double>();
            view.mAspect = variables["aspect"].as<double>();
            view.mNear = variables["near"].as<double>();
            view.mFar = variables["far"].as<double>();
            view.mWidth = variables["buffer-width"].as<unsigned int>();
            view.mHeight = variables["buffer-height"].as<unsigned int>();
            view.mCellRadius = variables["cell-radius"].as<int>();
            if (!variables["target-ndc"].empty())
            {
                std::array<double, 4> t{};
                std::istringstream stream(variables["target-ndc"].as<std::string>());
                char c = 0;
                if (!(stream >> t[0] >> c >> t[1] >> c >> t[2] >> c >> t[3]))
                    throw std::runtime_error("--target-ndc expects minx,miny,maxx,maxy");
                view.mTargetNdc = t;
            }
            constexpr double expiryDelay = 0;
            Resource::ImageManager imageManager(&vfs, expiryDelay);
            Resource::BgsmFileManager bgsmFileManager(&vfs, expiryDelay);
            runView(vfs, nifManager, imageManager, bgsmFileManager, esmData, readers, view, output);
        }
        return 0;
    }
}

int main(int argc, char* argv[])
{
    try
    {
        return run(argc, argv);
    }
    catch (const std::exception& e)
    {
        std::cerr << "occlusionplanedump: " << e.what() << '\n';
        return 1;
    }
}
