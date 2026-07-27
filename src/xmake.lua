target("tl")
    set_kind("static")
    add_files("**.cpp")
    -- Install only the public facade headers; the internal scsi/ and xfer/
    -- layers (and src/ private headers) stay out of the install tree.
    add_headerfiles("$(projectdir)/include/(tl/*.hpp)", {public = true})
    add_packages("nlohmann_json", {public = true})
