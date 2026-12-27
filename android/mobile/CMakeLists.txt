# liborcacore.so: the JNI surface the Compose app talks to (enabled with -DSLIC3R_BUILD_MOBILE_JNI=ON,
# which android/build-app.sh passes). It links the same static libslic3r the headless slicer CLI links,
# so the engine is byte-for-byte the M0 baseline; only the entry points differ.
add_library(orcacore SHARED jni/orcacore.cpp)
set_target_properties(orcacore PROPERTIES OUTPUT_NAME orcacore)
target_compile_features(orcacore PRIVATE cxx_std_17)
target_compile_definitions(orcacore PRIVATE
    BOOST_ALL_NO_LIB
    BOOST_SYSTEM_USE_UTF8
)
# Boost::log / TBB::tbb are what slicer_perf_test needs on top of libslic3r (src/slicer_perf_test/
# CMakeLists.txt); `log` provides __android_log_print.
target_link_libraries(orcacore PRIVATE libslic3r boost_headeronly Boost::log TBB::tbb log)
